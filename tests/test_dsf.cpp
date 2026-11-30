#include <string>
#include <cstdio>

#include "tbytevectorlist.h"
#include "tpropertymap.h"
#include "tag.h"
#include "id3v2tag.h"
#include "id3v2header.h"
#include "dsffile.h"
#include "plainfile.h"
#include <cppunit/extensions/HelperMacros.h>
#include "utils.h"

using namespace std;
using namespace TagLib;

namespace
{
  // Offsets and sizes of the DSF container chunks, taken from the DSF file
  // format specification.  All multi-byte integer fields are little-endian.

  // DSD chunk (28 bytes)
  const unsigned long long DsdChunkSize = 28;
  const unsigned long long FileSizeFieldOffset = 12;
  const unsigned long long MetadataOffsetFieldOffset = 20;

  // fmt chunk: the DSF chunk size field counts the whole chunk, including its
  // 12-byte header (52 bytes = 12-byte header + 40-byte payload).
  const unsigned long long FmtChunkOffset = 28;
  const unsigned long long FmtChunkTotalSize = 52;

  // data chunk
  const unsigned long long DataChunkOffset = 80;
  const unsigned long long DataChunkHeaderSize = 12;
  const unsigned long long AudioPayloadOffset = DataChunkOffset
    + DataChunkHeaderSize;  // the DSD audio payload starts at offset 92

  // ID3v2.4 header
  const unsigned long long ID3v2HeaderSize = 10;

  unsigned long long readLE64(const ByteVector &data, unsigned long long offset)
  {
    return data.mid(static_cast<unsigned int>(offset), 8).toULongLong(false);
  }

  // Reads a 28-bit synchsafe integer, as stored in the size field of an
  // ID3v2 tag header (four bytes, seven significant bits each).
  unsigned int readSynchsafe32(const ByteVector &data, unsigned long long offset)
  {
    unsigned int value = 0;
    for(int i = 0; i < 4; ++i) {
      value <<= 7;
      value |= static_cast<unsigned char>(
        data[static_cast<unsigned int>(offset + i)]);
    }
    return value;
  }

  ByteVector readWholeFile(const string &fileName)
  {
    return PlainFile(fileName.c_str()).readAll();
  }

  // Verifies the on-disk DSF container layout against the format contract:
  // chunk identifiers and sizes, the header-declared file size matching the
  // actual file range, and (when a tag is present) the metadata offset pointing
  // at a valid ID3v2 tag exactly at the end of the audio payload.
  void assertDsfLayout(const ByteVector &data, const string &context)
  {
    // DSD chunk
    CPPUNIT_ASSERT_MESSAGE(context, data.startsWith("DSD "));
    CPPUNIT_ASSERT_EQUAL_MESSAGE(context,
      static_cast<unsigned long long>(DsdChunkSize),
      readLE64(data, 4));

    const unsigned long long declaredFileSize =
      readLE64(data, FileSizeFieldOffset);
    const unsigned long long actualFileSize =
      static_cast<unsigned long long>(data.size());
    CPPUNIT_ASSERT_EQUAL_MESSAGE(context, actualFileSize, declaredFileSize);

    const unsigned long long metadataOffset =
      readLE64(data, MetadataOffsetFieldOffset);
    CPPUNIT_ASSERT_MESSAGE(context, metadataOffset <= actualFileSize);

    // fmt chunk
    CPPUNIT_ASSERT_MESSAGE(context,
      data.containsAt("fmt ", static_cast<unsigned int>(FmtChunkOffset)));
    CPPUNIT_ASSERT_EQUAL_MESSAGE(context,
      static_cast<unsigned long long>(FmtChunkTotalSize),
      readLE64(data, FmtChunkOffset + 4));

    // data chunk
    CPPUNIT_ASSERT_MESSAGE(context,
      data.containsAt("data", static_cast<unsigned int>(DataChunkOffset)));
    const unsigned long long dataChunkSize =
      readLE64(data, DataChunkOffset + 4);
    const unsigned long long audioEnd =
      DataChunkOffset + dataChunkSize;
    CPPUNIT_ASSERT_MESSAGE(context, audioEnd <= actualFileSize);

    // The header declaration, the actual file range and the metadata position
    // must describe the same material.  A zero metadata offset means "no tag".
    if(metadataOffset == 0) {
      CPPUNIT_ASSERT_EQUAL_MESSAGE(context, audioEnd, actualFileSize);
    }
    else {
      // The ID3v2 metadata chunk starts exactly where the audio ends and
      // extends to the declared end of the file.
      CPPUNIT_ASSERT_EQUAL_MESSAGE(context, audioEnd, metadataOffset);
      CPPUNIT_ASSERT_MESSAGE(context,
        data.containsAt("ID3", static_cast<unsigned int>(metadataOffset)));

      const unsigned int id3Size =
        readSynchsafe32(data, metadataOffset + 6) + ID3v2HeaderSize;
      CPPUNIT_ASSERT_EQUAL_MESSAGE(context, actualFileSize,
        metadataOffset + id3Size);
    }
  }

  // The DSD chunk's file-size and metadata-offset fields are updated on every
  // tag edit by design.  Every other byte of the container must stay untouched:
  // the chunk identifiers and sizes, the fmt payload and the DSD audio data.
  void assertAudioAndChunkLayoutUnchanged(const ByteVector &data,
                                          const ByteVector &original)
  {
    const unsigned int audioEnd =
      static_cast<unsigned int>(original.size());
    const unsigned int audioOffset =
      static_cast<unsigned int>(AudioPayloadOffset);

    // "DSD " identifier and DSD chunk size (the two 8-byte pointer fields that
    // follow are excluded as they are updated by the save operation).
    CPPUNIT_ASSERT(data.mid(0, 12) == original.mid(0, 12));
    // fmt chunk and data chunk header, including the data chunk size field.
    CPPUNIT_ASSERT(data.mid(28, audioOffset - 28)
                   == original.mid(28, audioOffset - 28));
    // The complete DSD audio payload.
    CPPUNIT_ASSERT(data.mid(audioOffset, audioEnd - audioOffset)
                   == original.mid(audioOffset, audioEnd - audioOffset));
  }
}  // namespace

class TestDSF : public CppUnit::TestFixture
{
  CPPUNIT_TEST_SUITE(TestDSF);
  CPPUNIT_TEST(testBasic);
  CPPUNIT_TEST(testTags);
  CPPUNIT_TEST(testSaveContractAndReopen);
  CPPUNIT_TEST(testTagChangesPreserveAudioLayout);
  CPPUNIT_TEST(testRepeatedEditUsesPersistedState);
  CPPUNIT_TEST_SUITE_END();

public:

  void testBasic()
  {
    DSF::File f(TEST_FILE_PATH_C("empty10ms.dsf"));
    CPPUNIT_ASSERT(f.audioProperties());
    CPPUNIT_ASSERT_EQUAL(0, f.audioProperties()->lengthInSeconds());
    CPPUNIT_ASSERT_EQUAL(10, f.audioProperties()->lengthInMilliseconds());
    CPPUNIT_ASSERT_EQUAL(5645, f.audioProperties()->bitrate());
    CPPUNIT_ASSERT_EQUAL(2, f.audioProperties()->channels());
    CPPUNIT_ASSERT_EQUAL(2822400, f.audioProperties()->sampleRate());
    CPPUNIT_ASSERT_EQUAL(1, f.audioProperties()->formatVersion());
    CPPUNIT_ASSERT_EQUAL(0, f.audioProperties()->formatID());
    CPPUNIT_ASSERT_EQUAL(2, f.audioProperties()->channelType());
    CPPUNIT_ASSERT_EQUAL(1, f.audioProperties()->bitsPerSample());
    CPPUNIT_ASSERT_EQUAL(static_cast<long long>(28224), f.audioProperties()->sampleCount());
    CPPUNIT_ASSERT_EQUAL(4096, f.audioProperties()->blockSizePerChannel());
  }

  void testTags()
  {
    ScopedFileCopy copy("empty10ms", ".dsf");
    string newname = copy.fileName();

    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT(f.properties().isEmpty());
      CPPUNIT_ASSERT_EQUAL(String(""), f.tag()->artist());
      f.tag()->setArtist("The Artist");
      PropertyMap properties = f.properties();
      properties["ALBUMARTIST"] = StringList("Album Artist");
      f.setProperties(properties);
      f.save();
    }

    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT_EQUAL(String("The Artist"), f.tag()->artist());
      CPPUNIT_ASSERT_EQUAL(String("The Artist"), f.properties()["ARTIST"].front());
      CPPUNIT_ASSERT_EQUAL(String("Album Artist"), f.properties()["ALBUMARTIST"].front());
      f.setProperties(PropertyMap());
      f.save();
    }

    // Check if file without tags is same as original empty file
    const ByteVector dsfData = PlainFile(TEST_FILE_PATH_C("empty10ms.dsf")).readAll();
    const ByteVector fileData = PlainFile(newname.c_str()).readAll();
    CPPUNIT_ASSERT(dsfData == fileData);
  }

  // Requirement 1: after editing the tag, the header declaration, the actual
  // file range and the metadata position describe the same material, and
  // reopening still yields the correct audio properties and tag.
  void testSaveContractAndReopen()
  {
    ScopedFileCopy copy("empty10ms", ".dsf");
    const string newname = copy.fileName();
    const ByteVector original = readWholeFile(newname);
    const unsigned long long originalSize =
      static_cast<unsigned long long>(original.size());

    // The source material carries no metadata chunk.
    CPPUNIT_ASSERT_EQUAL(0ULL, readLE64(original, MetadataOffsetFieldOffset));
    CPPUNIT_ASSERT_EQUAL(originalSize,
      readLE64(original, FileSizeFieldOffset));

    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT(f.isValid());
      f.tag()->setArtist("The Artist");
      f.tag()->setTitle("The Title");
      PropertyMap properties = f.properties();
      properties["ALBUMARTIST"] = StringList("Album Artist");
      CPPUNIT_ASSERT(f.setProperties(properties).isEmpty());
      CPPUNIT_ASSERT(f.save());
    }

    const ByteVector saved = readWholeFile(newname);
    assertDsfLayout(saved, "after first save");

    // The metadata chunk is appended behind the unchanged audio region.
    const unsigned long long metadataOffset =
      readLE64(saved, MetadataOffsetFieldOffset);
    CPPUNIT_ASSERT_EQUAL(originalSize, metadataOffset);

    // Reopen the saved file: audio properties and tag must both survive.
    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT(f.isValid());

      CPPUNIT_ASSERT(f.audioProperties());
      CPPUNIT_ASSERT_EQUAL(10, f.audioProperties()->lengthInMilliseconds());
      CPPUNIT_ASSERT_EQUAL(5645, f.audioProperties()->bitrate());
      CPPUNIT_ASSERT_EQUAL(2, f.audioProperties()->channels());
      CPPUNIT_ASSERT_EQUAL(2822400, f.audioProperties()->sampleRate());
      CPPUNIT_ASSERT_EQUAL(1, f.audioProperties()->formatVersion());
      CPPUNIT_ASSERT_EQUAL(0, f.audioProperties()->formatID());
      CPPUNIT_ASSERT_EQUAL(2, f.audioProperties()->channelType());
      CPPUNIT_ASSERT_EQUAL(1, f.audioProperties()->bitsPerSample());
      CPPUNIT_ASSERT_EQUAL(static_cast<long long>(28224),
                           f.audioProperties()->sampleCount());
      CPPUNIT_ASSERT_EQUAL(4096, f.audioProperties()->blockSizePerChannel());

      CPPUNIT_ASSERT_EQUAL(String("The Artist"), f.tag()->artist());
      CPPUNIT_ASSERT_EQUAL(String("The Title"), f.tag()->title());
      CPPUNIT_ASSERT_EQUAL(String("Album Artist"),
                           f.properties()["ALBUMARTIST"].front());

      // The tag as parsed by TagLib spans exactly the raw ID3v2 chunk.
      CPPUNIT_ASSERT_EQUAL(
        metadataOffset + f.tag()->header()->completeTagSize(),
        static_cast<unsigned long long>(saved.size()));
    }
  }

  // Requirement 2: adding and removing tags must not change the valid DSD
  // audio data nor the chunk layout; the audio end and the metadata start have
  // an explicit boundary at every step.
  void testTagChangesPreserveAudioLayout()
  {
    ScopedFileCopy copy("empty10ms", ".dsf");
    const string newname = copy.fileName();
    const ByteVector original = readWholeFile(newname);
    const unsigned long long originalSize =
      static_cast<unsigned long long>(original.size());

    // 1) Add a tag to a file without one: the metadata chunk starts at the
    //    former end of the file, i.e. directly behind the audio payload.
    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT(f.tag()->isEmpty());
      f.tag()->setArtist("The Artist");
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after tag added");

      CPPUNIT_ASSERT_EQUAL(originalSize,
        readLE64(data, MetadataOffsetFieldOffset));
      assertAudioAndChunkLayoutUnchanged(data, original);
      CPPUNIT_ASSERT(originalSize <
        static_cast<unsigned long long>(data.size()));
    }

    // 2) Grow the tag: the boundary stays at the audio end, only the region
    //    behind it changes.
    const String longTitle = longText(4096);
    {
      DSF::File f(newname.c_str());
      f.tag()->setTitle(longTitle);
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after tag grown");

      CPPUNIT_ASSERT_EQUAL(originalSize,
        readLE64(data, MetadataOffsetFieldOffset));
      assertAudioAndChunkLayoutUnchanged(data, original);
    }

    // 3) Shrink the tag again: the audio region and the boundary remain fixed.
    {
      DSF::File f(newname.c_str());
      f.tag()->setTitle("Short Title");
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after tag shrunk");

      CPPUNIT_ASSERT_EQUAL(originalSize,
        readLE64(data, MetadataOffsetFieldOffset));
      assertAudioAndChunkLayoutUnchanged(data, original);

      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT_EQUAL(String("The Artist"), f.tag()->artist());
      CPPUNIT_ASSERT_EQUAL(String("Short Title"), f.tag()->title());
    }

    // 4) Remove all tags: the file is truncated back to the audio end and is
    //    byte-for-byte identical to the original tagless material.
    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT(!f.tag()->isEmpty());
      // All frames used here map to unified properties, so an empty map
      // removes every frame.
      CPPUNIT_ASSERT(f.setProperties(PropertyMap()).isEmpty());
      CPPUNIT_ASSERT(f.tag()->isEmpty());
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after tag removed");

      CPPUNIT_ASSERT_EQUAL(0ULL,
        readLE64(data, MetadataOffsetFieldOffset));
      CPPUNIT_ASSERT_EQUAL(originalSize,
        static_cast<unsigned long long>(data.size()));
      CPPUNIT_ASSERT(original == data);
    }
  }

  // Requirement 2 (continued): later edits of the same file reuse the state
  // already in effect, instead of relocating the metadata chunk.
  void testRepeatedEditUsesPersistedState()
  {
    ScopedFileCopy copy("empty10ms", ".dsf");
    const string newname = copy.fileName();
    const ByteVector original = readWholeFile(newname);
    const unsigned long long audioEnd =
      static_cast<unsigned long long>(original.size());

    // First open-save cycle: establish the metadata chunk behind the audio.
    {
      DSF::File f(newname.c_str());
      f.tag()->setArtist("First Artist");
      CPPUNIT_ASSERT(f.save());
    }
    const ByteVector afterFirst = readWholeFile(newname);
    assertDsfLayout(afterFirst, "after first edit");
    const unsigned long long firstMetadataOffset =
      readLE64(afterFirst, MetadataOffsetFieldOffset);
    CPPUNIT_ASSERT_EQUAL(audioEnd, firstMetadataOffset);

    // Second cycle: the already effective metadata position is reused.
    {
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT_EQUAL(String("First Artist"), f.tag()->artist());
      f.tag()->setArtist("Second Artist");
      f.tag()->setTitle("Second Title");
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after second edit");
      CPPUNIT_ASSERT_EQUAL(firstMetadataOffset,
        readLE64(data, MetadataOffsetFieldOffset));

      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT_EQUAL(String("Second Artist"), f.tag()->artist());
      CPPUNIT_ASSERT_EQUAL(String("Second Title"), f.tag()->title());
    }

    // Saving without further changes leaves the file layout untouched.
    {
      const offset_t lengthBefore = PlainFile(newname.c_str()).length();
      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT(f.save());
      CPPUNIT_ASSERT_EQUAL(lengthBefore, PlainFile(newname.c_str()).length());

      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after unchanged save");
      CPPUNIT_ASSERT_EQUAL(firstMetadataOffset,
        readLE64(data, MetadataOffsetFieldOffset));
    }

    // Clearing the tags and adding new ones in later cycles keeps the audio
    // region intact and keeps the boundary at the audio end.
    {
      DSF::File f(newname.c_str());
      f.setProperties(PropertyMap());
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after clearing");
      CPPUNIT_ASSERT_EQUAL(0ULL,
        readLE64(data, MetadataOffsetFieldOffset));
      CPPUNIT_ASSERT(original == data);
    }
    {
      DSF::File f(newname.c_str());
      f.tag()->setArtist("Third Artist");
      CPPUNIT_ASSERT(f.save());
    }
    {
      const ByteVector data = readWholeFile(newname);
      assertDsfLayout(data, "after re-adding");
      CPPUNIT_ASSERT_EQUAL(audioEnd,
        readLE64(data, MetadataOffsetFieldOffset));
      assertAudioAndChunkLayoutUnchanged(data, original);

      DSF::File f(newname.c_str());
      CPPUNIT_ASSERT_EQUAL(String("Third Artist"), f.tag()->artist());
    }
  }

};

CPPUNIT_TEST_SUITE_REGISTRATION(TestDSF);
