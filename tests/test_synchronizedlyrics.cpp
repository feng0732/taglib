/***************************************************************************
    copyright           : (C) 2026 by the TagLib Team
    email               : taglib-devel@kde.org
 ***************************************************************************/

/***************************************************************************
 *   This library is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU Lesser General Public License version   *
 *   2.1 as published by the Free Software Foundation.                     *
 *                                                                         *
 *   This library is distributed in the hope that it will be useful, but   *
 *   WITHOUT ANY WARRANTY; without even the implied warranty of            *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU     *
 *   Lesser General Public License for more details.                       *
 *                                                                         *
 *   You should have received a copy of the GNU Lesser General Public      *
 *   License along with this library; if not, write to the Free Software   *
 *   Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA         *
 *   02110-1301  USA                                                       *
 *                                                                         *
 *   Alternatively, this file is available under the Mozilla Public        *
 *   License Version 1.1.  You may obtain a copy of the License at         *
 *   http://www.mozilla.org/MPL/                                           *
 ***************************************************************************/

// Tests for the ID3v2 synchronized lyrics frame (SYLT), based on the ID3v2
// frame layout and its text encoding contract:
//
//   <text encoding>      1 byte  (0=Latin1, 1=UTF-16, 3=UTF-8)
//   <language>           3 bytes ISO-639-2
//   <timestamp format>   1 byte  (1=MPEG frames, 2=milliseconds)
//   <content type>       1 byte
//   <content descriptor> text + delimiter
//   (<text> <delimiter> <4 byte timestamp>)*
//
// The checks pin down that both timestamp units survive parse and save, the
// descriptor and the synched text can be restored independently, characters
// adjacent to encoding boundaries are not folded into the timestamp, and a
// truncated trailing event is never reported as a complete lyric line.

#include <cassert>
#include <string>

#include "tstring.h"
#include "tbytevector.h"
#include "tbytevectorstream.h"
#include "id3v2tag.h"
#include "id3v2framefactory.h"
#include "mpegfile.h"
#include "synchronizedlyricsframe.h"
#include <cppunit/extensions/HelperMacros.h>
#include "utils.h"

using namespace std;
using namespace TagLib;

namespace
{
  // A factory with its own private settings, so the test does not depend on
  // (and cannot be disturbed by) the process-wide default text encoding set by
  // other test suites.
  class LocalFrameFactory : public ID3v2::FrameFactory
  {
  public:
    LocalFrameFactory() = default;
    ~LocalFrameFactory() = default;
  };

  // Wraps SYLT field data (everything after the 10 byte frame header) in a
  // complete frame with a correct, self-consistent size field.
  ByteVector syltFrame(const ByteVector &fields)
  {
    ByteVector frame("SYLT", 4);
    frame.append(ByteVector::fromUInt(fields.size()));
    frame.append(ByteVector("\x00\x00", 2));   // frame flags
    frame.append(fields);
    return frame;
  }

  // Builds the common six byte frame header of the field data.
  ByteVector syltHeader(String::Type encoding, const char *language,
                        ID3v2::SynchronizedLyricsFrame::TimestampFormat ts,
                        ID3v2::SynchronizedLyricsFrame::Type type)
  {
    ByteVector fields;
    fields.append(static_cast<char>(encoding));
    fields.append(ByteVector(language, 3));
    fields.append(static_cast<char>(ts));
    fields.append(static_cast<char>(type));
    return fields;
  }
}  // namespace

class TestSynchronizedLyricsFrame : public CppUnit::TestFixture
{
  CPPUNIT_TEST_SUITE(TestSynchronizedLyricsFrame);
  CPPUNIT_TEST(testParseMpegFrameTimestampsLatin1);
  CPPUNIT_TEST(testParseMillisecondTimestampsLatin1);
  CPPUNIT_TEST(testParseUTF16LEInheritedEndianness);
  CPPUNIT_TEST(testParseUTF16BEInheritedEndianness);
  CPPUNIT_TEST(testParseUTF16WithBomOnEveryEntry);
  CPPUNIT_TEST(testParseUTF8MultibyteText);
  CPPUNIT_TEST(testCharacterBeforeUTF16DelimiterIsNotTimestamp);
  CPPUNIT_TEST(testCharacterBeforeLatin1DelimiterIsNotTimestamp);
  CPPUNIT_TEST(testDescriptionAndTextRestoredIndependently);
  CPPUNIT_TEST(testInvalidEnumerationBytes);
  CPPUNIT_TEST(testTruncatedFrames);
  CPPUNIT_TEST(testTrailingEventWithoutTimestamp);
  CPPUNIT_TEST(testRenderKeepsTimestampUnitAndEncoding);
  CPPUNIT_TEST(testRenderUTF16BomPositionsAndRoundTrip);
  CPPUNIT_TEST(testRenderRoundTripIsStable);
  CPPUNIT_TEST(testRenderFallsBackToPlaceholderLanguage);
  CPPUNIT_TEST(testRenderRoundTripViaID3v2TagV3AndV4);
  CPPUNIT_TEST(testSaveAndReopenMpegFile);
  CPPUNIT_TEST(testReadAndSaveExternalFile);
  CPPUNIT_TEST_SUITE_END();

public:

  using Frame = ID3v2::SynchronizedLyricsFrame;

  // The two timestamp formats are distinct units and must be reported as such
  // rather than being normalized to milliseconds.
  void testParseMpegFrameTimestampsLatin1()
  {
    ByteVector fields =
      syltHeader(String::Latin1, "eng", Frame::AbsoluteMpegFrames,
                 Frame::Lyrics);
    fields.append(ByteVector("descriptor\x00", 11));
    fields.append(ByteVector("first\x00", 6));
    fields.append(ByteVector::fromUInt(384));
    fields.append(ByteVector("second\x00", 7));
    fields.append(ByteVector::fromUInt(768));

    Frame f(syltFrame(fields));
    CPPUNIT_ASSERT_EQUAL(String::Latin1, f.textEncoding());
    CPPUNIT_ASSERT_EQUAL(ByteVector("eng", 3), f.language());
    CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMpegFrames, f.timestampFormat());
    CPPUNIT_ASSERT_EQUAL(Frame::Lyrics, f.type());
    CPPUNIT_ASSERT_EQUAL(String("descriptor"), f.description());
    CPPUNIT_ASSERT_EQUAL(String("descriptor"), f.toString());

    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT_EQUAL(String("first"), stl[0].text);
    CPPUNIT_ASSERT_EQUAL(384u, stl[0].time);
    CPPUNIT_ASSERT_EQUAL(String("second"), stl[1].text);
    CPPUNIT_ASSERT_EQUAL(768u, stl[1].time);
  }

  void testParseMillisecondTimestampsLatin1()
  {
    ByteVector fields =
      syltHeader(String::Latin1, "deu", Frame::AbsoluteMilliseconds,
                 Frame::TextTranscription);
    fields.append(ByteVector("\x00", 1));   // empty descriptor
    fields.append(ByteVector("eins\x00", 5));
    fields.append(ByteVector::fromUInt(1234));
    fields.append(ByteVector("zwei\x00", 5));
    fields.append(ByteVector::fromUInt(4567));

    Frame f(syltFrame(fields));
    CPPUNIT_ASSERT(f.description().isEmpty());
    CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMilliseconds, f.timestampFormat());
    CPPUNIT_ASSERT_EQUAL(Frame::TextTranscription, f.type());

    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT_EQUAL(1234u, stl[0].time);
    CPPUNIT_ASSERT_EQUAL(String("eins"), stl[0].text);
    CPPUNIT_ASSERT_EQUAL(4567u, stl[1].time);
    CPPUNIT_ASSERT_EQUAL(String("zwei"), stl[1].text);
  }

  // With UTF-16 the BOM is only present in the descriptor; the following
  // strings have no BOM and must inherit the endianness found there.
  void testParseUTF16LEInheritedEndianness()
  {
    ByteVector fields =
      syltHeader(String::UTF16, "eng", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields.append(ByteVector("\xff\xfe", 2));       // descriptor BOM, LE
    fields.append(ByteVector("d\x00\x00\x00", 4)); // "d" + delimiter
    // No BOM on the entries: little endian code units. Split the literals so
    // that the greedy \x escape cannot swallow the following 'a'/'b'.
    fields.append(ByteVector("a" "\x00" "b" "\x00\x00\x00", 6));
    fields.append(ByteVector::fromUInt(100));
    fields.append(ByteVector("c\x00\x00\x00", 4));       // "c" + delimiter
    fields.append(ByteVector::fromUInt(200));

    Frame f(syltFrame(fields));
    CPPUNIT_ASSERT_EQUAL(String::UTF16, f.textEncoding());
    CPPUNIT_ASSERT_EQUAL(String("d"), f.description());

    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT(stl[0].text == L"ab");
    CPPUNIT_ASSERT_EQUAL(100u, stl[0].time);
    CPPUNIT_ASSERT(stl[1].text == L"c");
    CPPUNIT_ASSERT_EQUAL(200u, stl[1].time);
  }

  void testParseUTF16BEInheritedEndianness()
  {
    ByteVector fields =
      syltHeader(String::UTF16, "eng", Frame::AbsoluteMpegFrames,
                 Frame::Lyrics);
    fields.append(ByteVector("\xfe\xff", 2));       // descriptor BOM, BE
    fields.append(ByteVector("\x00" "d" "\x00\x00", 4)); // "d" + delimiter
    // Big endian code units, no BOM on the entries.
    fields.append(ByteVector("\x00" "a" "\x00" "b" "\x00\x00", 6));
    fields.append(ByteVector::fromUInt(11));
    fields.append(ByteVector("\x00" "c" "\x00\x00", 4));
    fields.append(ByteVector::fromUInt(22));

    Frame f(syltFrame(fields));
    CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMpegFrames, f.timestampFormat());
    CPPUNIT_ASSERT_EQUAL(String("d"), f.description());

    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT(stl[0].text == L"ab");
    CPPUNIT_ASSERT_EQUAL(11u, stl[0].time);
    CPPUNIT_ASSERT(stl[1].text == L"c");
    CPPUNIT_ASSERT_EQUAL(22u, stl[1].time);
  }

  // A BOM repeated on every synched string must be consumed as a BOM and not
  // become part of the lyric text.
  void testParseUTF16WithBomOnEveryEntry()
  {
    ByteVector fields =
      syltHeader(String::UTF16, "jpn", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields.append(ByteVector("\xff\xfe", 2));       // descriptor BOM
    fields.append(ByteVector("d\x00\x00\x00", 4)); // "d" + delimiter
    fields.append(ByteVector("\xff\xfe", 2));       // entry BOM
    fields.append(ByteVector("a\x00\x00\x00", 4)); // "a" + delimiter
    fields.append(ByteVector::fromUInt(1));
    fields.append(ByteVector("\xff\xfe", 2));       // entry BOM
    fields.append(ByteVector("b\x00\x00\x00", 4)); // "b" + delimiter
    fields.append(ByteVector::fromUInt(2));

    Frame f(syltFrame(fields));
    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT(stl[0].text == L"a");
    CPPUNIT_ASSERT_EQUAL(1u, stl[0].time);
    CPPUNIT_ASSERT(stl[1].text == L"b");
    CPPUNIT_ASSERT_EQUAL(2u, stl[1].time);
  }

  // Multibyte UTF-8 sequences must survive intact, including characters whose
  // encoded form contains bytes with the high bit set.
  void testParseUTF8MultibyteText()
  {
    const String description(L"説明");
    const String first(L"歌詞");
    const String second(L"終わり");

    ByteVector fields =
      syltHeader(String::UTF8, "jpn", Frame::AbsoluteMpegFrames,
                 Frame::Lyrics);
    fields.append(description.data(String::UTF8));
    fields.append(ByteVector("\x00", 1));
    fields.append(first.data(String::UTF8));
    fields.append(ByteVector("\x00", 1));
    fields.append(ByteVector::fromUInt(384));
    fields.append(second.data(String::UTF8));
    fields.append(ByteVector("\x00", 1));
    fields.append(ByteVector::fromUInt(768));

    Frame f(syltFrame(fields));
    CPPUNIT_ASSERT_EQUAL(String::UTF8, f.textEncoding());
    CPPUNIT_ASSERT_EQUAL(ByteVector("jpn", 3), f.language());
    CPPUNIT_ASSERT(f.description() == description);

    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT(stl[0].text == first);
    CPPUNIT_ASSERT_EQUAL(384u, stl[0].time);
    CPPUNIT_ASSERT(stl[1].text == second);
    CPPUNIT_ASSERT_EQUAL(768u, stl[1].time);
  }

  // U+00FF is encoded "ff 00" in UTF-16LE; followed by the "00 00" delimiter
  // the bytes read "ff 00 00 00". The trailing null of the character must not
  // be joined with the delimiter, and the following four timestamp bytes must
  // remain the timestamp rather than being swallowed by the text.
  void testCharacterBeforeUTF16DelimiterIsNotTimestamp()
  {
    ByteVector fields =
      syltHeader(String::UTF16, "eng", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields.append(ByteVector("\xff\xfe", 2));       // descriptor BOM, LE
    fields.append(ByteVector("d\x00\x00\x00", 4));
    fields.append(ByteVector("\xff\x00", 2));       // U+00FF, no BOM
    fields.append(ByteVector("\x00\x00", 2));       // delimiter
    fields.append(ByteVector::fromUInt(0x01020304));
    fields.append(ByteVector("a\x00\x00\x00", 4)); // "a" + delimiter
    fields.append(ByteVector::fromUInt(0x05060708));

    Frame f(syltFrame(fields));
    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl.size());
    CPPUNIT_ASSERT(stl[0].text == L"ÿ");
    CPPUNIT_ASSERT_EQUAL(0x01020304u, stl[0].time);
    CPPUNIT_ASSERT(stl[1].text == L"a");
    CPPUNIT_ASSERT_EQUAL(0x05060708u, stl[1].time);

    // U+0100 is "00 01" and is immediately followed by the "00 00" delimiter,
    // so a delimiter search that ignores code unit alignment would cut into
    // the character.
    ByteVector fields2 =
      syltHeader(String::UTF16, "eng", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields2.append(ByteVector("\xff\xfe", 2));
    fields2.append(ByteVector("d\x00\x00\x00", 4));
    fields2.append(ByteVector("\x00\x01", 2));      // U+0100
    fields2.append(ByteVector("\x00\x00", 2));      // delimiter
    fields2.append(ByteVector::fromUInt(11));
    fields2.append(ByteVector("b\x00\x00\x00", 4));
    fields2.append(ByteVector::fromUInt(22));

    Frame g(syltFrame(fields2));
    Frame::SynchedTextList stl2 = g.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, stl2.size());
    CPPUNIT_ASSERT(stl2[0].text == L"Ā");
    CPPUNIT_ASSERT_EQUAL(11u, stl2[0].time);
    CPPUNIT_ASSERT(stl2[1].text == L"b");
    CPPUNIT_ASSERT_EQUAL(22u, stl2[1].time);
  }

  // In Latin1 a character with value 0xFF sits directly ahead of the single
  // null delimiter; it must stay part of the text and leave the timestamp
  // untouched.
  void testCharacterBeforeLatin1DelimiterIsNotTimestamp()
  {
    ByteVector fields =
      syltHeader(String::Latin1, "eng", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields.append(ByteVector("d\x00", 2));
    fields.append(ByteVector("\xff\x00", 2));       // U+00FF + delimiter
    fields.append(ByteVector::fromUInt(0xaabbccdd));

    Frame f(syltFrame(fields));
    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(1u, stl.size());
    CPPUNIT_ASSERT(stl[0].text == L"ÿ");
    CPPUNIT_ASSERT_EQUAL(0xaabbccddu, stl[0].time);
  }

  // Descriptor and lyric body are separate fields; setting one must leave the
  // other independently restorable after a round trip.
  void testDescriptionAndTextRestoredIndependently()
  {
    Frame f(String::UTF8);
    f.setLanguage(ByteVector("kor", 3));
    f.setTimestampFormat(Frame::AbsoluteMilliseconds);
    f.setType(Frame::Lyrics);
    f.setDescription(String(L"제목"));
    Frame::SynchedTextList stl;
    stl.append(Frame::SynchedText(10, String(L"노래")));
    stl.append(Frame::SynchedText(20, String(L"가사")));
    f.setSynchedText(stl);

    Frame reparsed(f.render());
    CPPUNIT_ASSERT(reparsed.description() == String(L"제목"));
    CPPUNIT_ASSERT_EQUAL(ByteVector("kor", 3), reparsed.language());
    Frame::SynchedTextList reparsedStl = reparsed.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, reparsedStl.size());
    CPPUNIT_ASSERT(reparsedStl[0].text == String(L"노래"));
    CPPUNIT_ASSERT_EQUAL(10u, reparsedStl[0].time);
    CPPUNIT_ASSERT(reparsedStl[1].text == String(L"가사"));
    CPPUNIT_ASSERT_EQUAL(20u, reparsedStl[1].time);
  }

  // Undefined timestamp format and content type bytes are mapped to the safe
  // enumeration defaults instead of being cast blindly.
  void testInvalidEnumerationBytes()
  {
    ByteVector fields =
      syltHeader(String::Latin1, "eng",
                 static_cast<Frame::TimestampFormat>(0x03),
                 static_cast<Frame::Type>(0x09));
    fields.append(ByteVector("d\x00", 2));
    fields.append(ByteVector("x\x00", 2));
    fields.append(ByteVector::fromUInt(5));

    Frame f(syltFrame(fields));
    CPPUNIT_ASSERT_EQUAL(Frame::Unknown, f.timestampFormat());
    CPPUNIT_ASSERT_EQUAL(Frame::Other, f.type());
    CPPUNIT_ASSERT_EQUAL(String("d"), f.description());
    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(1u, stl.size());
    CPPUNIT_ASSERT_EQUAL(String("x"), stl[0].text);
    CPPUNIT_ASSERT_EQUAL(5u, stl[0].time);
  }

  // Frames shorter than the seven byte fixed header must not produce events or
  // crash, and a missing descriptor delimiter aborts before event parsing.
  void testTruncatedFrames()
  {
    {
      ByteVector fields;
      fields.append(static_cast<char>(String::Latin1));
      fields.append(ByteVector("eng", 3));
      fields.append(ByteVector("\x02\x01", 2));   // six bytes total
      Frame f(syltFrame(fields));
      CPPUNIT_ASSERT(f.synchedText().isEmpty());
    }
    {
      // Fixed header plus an unterminated descriptor (no delimiter at all).
      ByteVector fields =
        syltHeader(String::Latin1, "eng", Frame::AbsoluteMilliseconds,
                   Frame::Lyrics);
      fields.append(ByteVector("no delimiter", 12));
      Frame f(syltFrame(fields));
      CPPUNIT_ASSERT(f.description().isEmpty());
      CPPUNIT_ASSERT(f.synchedText().isEmpty());
    }
  }

  // A trailing text without its four byte timestamp is an incomplete event and
  // must not be reported as a lyric line; the complete events stay intact.
  void testTrailingEventWithoutTimestamp()
  {
    ByteVector fields =
      syltHeader(String::Latin1, "eng", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields.append(ByteVector("d\x00", 2));
    fields.append(ByteVector("complete\x00", 9));
    fields.append(ByteVector::fromUInt(42));
    fields.append(ByteVector("incomplete\x00", 11));   // no timestamp follows

    Frame f(syltFrame(fields));
    Frame::SynchedTextList stl = f.synchedText();
    CPPUNIT_ASSERT_EQUAL(1u, stl.size());
    CPPUNIT_ASSERT_EQUAL(String("complete"), stl[0].text);
    CPPUNIT_ASSERT_EQUAL(42u, stl[0].time);

    // The same applies when only part of the timestamp is present.
    ByteVector fields2 =
      syltHeader(String::Latin1, "eng", Frame::AbsoluteMilliseconds,
                 Frame::Lyrics);
    fields2.append(ByteVector("d\x00", 2));
    fields2.append(ByteVector("complete\x00", 9));
    fields2.append(ByteVector::fromUInt(7));
    fields2.append(ByteVector("partial\x00\x00\x01", 9));
    Frame g(syltFrame(fields2));
    Frame::SynchedTextList stl2 = g.synchedText();
    CPPUNIT_ASSERT_EQUAL(1u, stl2.size());
    CPPUNIT_ASSERT_EQUAL(String("complete"), stl2[0].text);
    CPPUNIT_ASSERT_EQUAL(7u, stl2[0].time);
  }

  // Rendering preserves the selected timestamp unit, language and content.
  void testRenderKeepsTimestampUnitAndEncoding()
  {
    Frame f(String::Latin1);
    f.setLanguage(ByteVector("eng", 3));
    f.setTimestampFormat(Frame::AbsoluteMpegFrames);
    f.setType(Frame::Lyrics);
    f.setDescription("foo");
    Frame::SynchedTextList stl;
    stl.append(Frame::SynchedText(384, "first"));
    stl.append(Frame::SynchedText(768, "second"));
    f.setSynchedText(stl);

    Frame reparsed(f.render());
    CPPUNIT_ASSERT_EQUAL(String::Latin1, reparsed.textEncoding());
    CPPUNIT_ASSERT_EQUAL(ByteVector("eng", 3), reparsed.language());
    CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMpegFrames,
                         reparsed.timestampFormat());
    CPPUNIT_ASSERT_EQUAL(Frame::Lyrics, reparsed.type());
    CPPUNIT_ASSERT_EQUAL(String("foo"), reparsed.description());
    Frame::SynchedTextList reparsedStl = reparsed.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, reparsedStl.size());
    CPPUNIT_ASSERT_EQUAL(String("first"), reparsedStl[0].text);
    CPPUNIT_ASSERT_EQUAL(384u, reparsedStl[0].time);
    CPPUNIT_ASSERT_EQUAL(String("second"), reparsedStl[1].text);
    CPPUNIT_ASSERT_EQUAL(768u, reparsedStl[1].time);
  }

  // TagLib renders every UTF-16 string with its own BOM; the BOM of the
  // descriptor has to appear before the descriptor delimiter, and the BOMs
  // must be consumed on parsing so they never leak into the lyric text.
  void testRenderUTF16BomPositionsAndRoundTrip()
  {
    Frame f(String::UTF16);
    f.setLanguage(ByteVector("jpn", 3));
    f.setTimestampFormat(Frame::AbsoluteMilliseconds);
    f.setType(Frame::Lyrics);
    f.setDescription(String(L"説明"));
    Frame::SynchedTextList stl;
    stl.append(Frame::SynchedText(100, String(L"歌詞")));
    stl.append(Frame::SynchedText(200, String(L"終わり")));
    f.setSynchedText(stl);

    const ByteVector rendered = f.render();
    // One BOM for the descriptor and one for each synched entry.
    int bomCount = 0;
    int bom = rendered.find(ByteVector("\xff\xfe", 2));
    while(bom != -1) {
      ++bomCount;
      bom = rendered.find(ByteVector("\xff\xfe", 2),
                          static_cast<unsigned int>(bom + 2));
    }
    CPPUNIT_ASSERT_EQUAL(3, bomCount);
    // The descriptor BOM sits inside the field data and before its delimiter.
    const int firstBom = rendered.find(ByteVector("\xff\xfe", 2));
    const int firstDelimiter = rendered.find(
      ByteVector("\x00\x00", 2), 10, 2);
    CPPUNIT_ASSERT(firstBom >= 10);
    CPPUNIT_ASSERT(firstBom < firstDelimiter);

    Frame reparsed(rendered);
    CPPUNIT_ASSERT_EQUAL(String::UTF16, reparsed.textEncoding());
    CPPUNIT_ASSERT(reparsed.description() == String(L"説明"));
    Frame::SynchedTextList reparsedStl = reparsed.synchedText();
    CPPUNIT_ASSERT_EQUAL(2u, reparsedStl.size());
    CPPUNIT_ASSERT(reparsedStl[0].text == String(L"歌詞"));
    CPPUNIT_ASSERT_EQUAL(100u, reparsedStl[0].time);
    CPPUNIT_ASSERT(reparsedStl[1].text == String(L"終わり"));
    CPPUNIT_ASSERT_EQUAL(200u, reparsedStl[1].time);
  }

  // Parsing rendered output and rendering it again must be byte identical.
  void testRenderRoundTripIsStable()
  {
    Frame f(String::UTF8);
    f.setLanguage(ByteVector("jpn", 3));
    f.setTimestampFormat(Frame::AbsoluteMpegFrames);
    f.setType(Frame::TextTranscription);
    f.setDescription(String(L"説明"));
    Frame::SynchedTextList stl;
    stl.append(Frame::SynchedText(384, String(L"歌詞")));
    stl.append(Frame::SynchedText(768, String(L"終わり")));
    f.setSynchedText(stl);

    const ByteVector first = f.render();
    Frame reparsed(first);
    CPPUNIT_ASSERT_EQUAL(first, reparsed.render());
  }

  // A language that is not exactly three bytes is replaced by "XXX".
  void testRenderFallsBackToPlaceholderLanguage()
  {
    Frame f(String::Latin1);
    f.setLanguage(ByteVector("en", 2));
    f.setTimestampFormat(Frame::AbsoluteMilliseconds);
    f.setDescription("d");
    Frame::SynchedTextList stl;
    stl.append(Frame::SynchedText(1, "x"));
    f.setSynchedText(stl);

    // The frame layout is 10 header bytes, one encoding byte, then language.
    const ByteVector rendered = f.render();
    CPPUNIT_ASSERT_EQUAL(ByteVector("XXX", 3), rendered.mid(11, 3));

    Frame reparsed(rendered);
    CPPUNIT_ASSERT_EQUAL(ByteVector("XXX", 3), reparsed.language());
  }

  // Through an ID3v2 tag, non-Latin1 text is downgraded to UTF-16 for v2.3
  // while v2.4 keeps UTF-8; in both versions the lyrics keep their meaning,
  // language and MPEG frame timestamps.
  void testRenderRoundTripViaID3v2TagV3AndV4()
  {
    const String description(L"説明");
    Frame::SynchedTextList original;
    original.append(Frame::SynchedText(384, String(L"歌詞")));
    original.append(Frame::SynchedText(768, String(L"終わり")));

    for(const auto version : {ID3v2::v3, ID3v2::v4}) {
      ID3v2::Tag tag;
      auto *sylt = new Frame(String::UTF8);
      sylt->setLanguage(ByteVector("jpn", 3));
      sylt->setTimestampFormat(Frame::AbsoluteMpegFrames);
      sylt->setType(Frame::Lyrics);
      sylt->setDescription(description);
      sylt->setSynchedText(original);
      tag.addFrame(sylt);

      const ByteVector rendered = tag.render(version);
      const int frameOffset = rendered.find(ByteVector("SYLT", 4));
      CPPUNIT_ASSERT(frameOffset >= 0);

      Frame reparsed(rendered.mid(static_cast<unsigned int>(frameOffset)));
      if(version == ID3v2::v3)
        CPPUNIT_ASSERT_EQUAL(String::UTF16, reparsed.textEncoding());
      else
        CPPUNIT_ASSERT_EQUAL(String::UTF8, reparsed.textEncoding());

      CPPUNIT_ASSERT_EQUAL(ByteVector("jpn", 3), reparsed.language());
      CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMpegFrames,
                           reparsed.timestampFormat());
      CPPUNIT_ASSERT(reparsed.description() == description);
      Frame::SynchedTextList stl = reparsed.synchedText();
      CPPUNIT_ASSERT_EQUAL(2u, stl.size());
      CPPUNIT_ASSERT(stl[0].text == original[0].text);
      CPPUNIT_ASSERT_EQUAL(384u, stl[0].time);
      CPPUNIT_ASSERT(stl[1].text == original[1].text);
      CPPUNIT_ASSERT_EQUAL(768u, stl[1].time);
    }
  }

  // Saving a tag that carries a SYLT frame and reopening the file must yield
  // the same lyrics, including their timestamp unit and every event.
  void testSaveAndReopenMpegFile()
  {
    ByteVector audio;
    for(int i = 0; i < 10; ++i)
      audio.append(ByteVector("\xff\xfb\x90\x00", 4) +
                   ByteVector(413, '\0'));

    ByteVectorStream stream(audio);
    {
      MPEG::File file(&stream, false);
      auto *sylt = new Frame(String::Latin1);
      sylt->setLanguage(ByteVector("eng", 3));
      sylt->setTimestampFormat(Frame::AbsoluteMilliseconds);
      sylt->setType(Frame::TextTranscription);
      sylt->setDescription("saved descriptor");
      Frame::SynchedTextList stl;
      stl.append(Frame::SynchedText(100, "one"));
      stl.append(Frame::SynchedText(200, "two"));
      sylt->setSynchedText(stl);
      file.ID3v2Tag(true)->addFrame(sylt);
      CPPUNIT_ASSERT(file.save(MPEG::File::ID3v2, File::StripOthers,
                               ID3v2::v4));
    }
    {
      MPEG::File file(&stream, false);
      CPPUNIT_ASSERT(file.hasID3v2Tag());
      const ID3v2::FrameList frames = file.ID3v2Tag()->frameList("SYLT");
      CPPUNIT_ASSERT_EQUAL(1u, frames.size());
      auto *reparsed = dynamic_cast<Frame *>(frames.front());
      CPPUNIT_ASSERT(reparsed);
      assert(reparsed != nullptr);
      CPPUNIT_ASSERT_EQUAL(ByteVector("eng", 3), reparsed->language());
      CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMilliseconds,
                           reparsed->timestampFormat());
      CPPUNIT_ASSERT_EQUAL(Frame::TextTranscription, reparsed->type());
      CPPUNIT_ASSERT_EQUAL(String("saved descriptor"),
                           reparsed->description());
      Frame::SynchedTextList stl = reparsed->synchedText();
      CPPUNIT_ASSERT_EQUAL(2u, stl.size());
      CPPUNIT_ASSERT_EQUAL(String("one"), stl[0].text);
      CPPUNIT_ASSERT_EQUAL(100u, stl[0].time);
      CPPUNIT_ASSERT_EQUAL(String("two"), stl[1].text);
      CPPUNIT_ASSERT_EQUAL(200u, stl[1].time);
    }
  }

  // Reads a tag written by an external tool (handcrafted bytes, not produced
  // by TagLib) containing two SYLT frames with different units and encodings.
  // Saving the reopened file must preserve both frames' meaning, and reading
  // the saved file back must give the same lyrics.
  //
  // A private LocalFrameFactory is used so that a process-wide default text
  // encoding enabled by another test suite cannot override the encodings that
  // were stored in the file.
  void testReadAndSaveExternalFile()
  {
    const ScopedFileCopy copy("synchronized_lyrics", ".id3");
    const string fileName = copy.fileName();

    const String jpnDescription(L"説明");
    const String jpnFirst(L"歌詞");
    const String jpnSecond(L"終わり");

    LocalFrameFactory factory;
    {
      MPEG::File file(fileName.c_str(), false,
                      AudioProperties::Average, &factory);
      CPPUNIT_ASSERT(file.isValid());
      CPPUNIT_ASSERT(file.hasID3v2Tag());
      CPPUNIT_ASSERT_EQUAL(String("Synchronized Lyrics"),
                           file.ID3v2Tag()->title());
      const ID3v2::FrameList frames = file.ID3v2Tag()->frameList("SYLT");
      CPPUNIT_ASSERT_EQUAL(2u, frames.size());

      auto *latin1 = dynamic_cast<Frame *>(frames[0]);
      CPPUNIT_ASSERT(latin1);
      assert(latin1 != nullptr);
      CPPUNIT_ASSERT_EQUAL(String::Latin1, latin1->textEncoding());
      CPPUNIT_ASSERT_EQUAL(ByteVector("eng", 3), latin1->language());
      CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMilliseconds,
                           latin1->timestampFormat());
      CPPUNIT_ASSERT_EQUAL(String("descriptor"), latin1->description());
      Frame::SynchedTextList first = latin1->synchedText();
      CPPUNIT_ASSERT_EQUAL(2u, first.size());
      CPPUNIT_ASSERT_EQUAL(String("first line"), first[0].text);
      CPPUNIT_ASSERT_EQUAL(1234u, first[0].time);
      CPPUNIT_ASSERT_EQUAL(String("second line"), first[1].text);
      CPPUNIT_ASSERT_EQUAL(5678u, first[1].time);

      auto *utf8 = dynamic_cast<Frame *>(frames[1]);
      CPPUNIT_ASSERT(utf8);
      assert(utf8 != nullptr);
      CPPUNIT_ASSERT_EQUAL(String::UTF8, utf8->textEncoding());
      CPPUNIT_ASSERT_EQUAL(ByteVector("jpn", 3), utf8->language());
      CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMpegFrames,
                           utf8->timestampFormat());
      CPPUNIT_ASSERT(utf8->description() == jpnDescription);
      Frame::SynchedTextList second = utf8->synchedText();
      CPPUNIT_ASSERT_EQUAL(2u, second.size());
      CPPUNIT_ASSERT(second[0].text == jpnFirst);
      CPPUNIT_ASSERT_EQUAL(384u, second[0].time);
      CPPUNIT_ASSERT(second[1].text == jpnSecond);
      CPPUNIT_ASSERT_EQUAL(768u, second[1].time);

      // Saving must keep the same lyrics semantics.
      CPPUNIT_ASSERT(file.save(MPEG::File::ID3v2, File::StripOthers,
                               ID3v2::v4));
    }
    {
      MPEG::File file(fileName.c_str(), false,
                      AudioProperties::Average, &factory);
      const ID3v2::FrameList frames = file.ID3v2Tag()->frameList("SYLT");
      CPPUNIT_ASSERT_EQUAL(2u, frames.size());

      auto *latin1 = dynamic_cast<Frame *>(frames[0]);
      CPPUNIT_ASSERT(latin1);
      assert(latin1 != nullptr);
      CPPUNIT_ASSERT_EQUAL(String::Latin1, latin1->textEncoding());
      CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMilliseconds,
                           latin1->timestampFormat());
      CPPUNIT_ASSERT_EQUAL(String("descriptor"), latin1->description());
      Frame::SynchedTextList first = latin1->synchedText();
      CPPUNIT_ASSERT_EQUAL(2u, first.size());
      CPPUNIT_ASSERT_EQUAL(String("first line"), first[0].text);
      CPPUNIT_ASSERT_EQUAL(1234u, first[0].time);
      CPPUNIT_ASSERT_EQUAL(String("second line"), first[1].text);
      CPPUNIT_ASSERT_EQUAL(5678u, first[1].time);

      auto *utf8 = dynamic_cast<Frame *>(frames[1]);
      CPPUNIT_ASSERT(utf8);
      assert(utf8 != nullptr);
      CPPUNIT_ASSERT_EQUAL(String::UTF8, utf8->textEncoding());
      CPPUNIT_ASSERT_EQUAL(Frame::AbsoluteMpegFrames,
                           utf8->timestampFormat());
      CPPUNIT_ASSERT(utf8->description() == jpnDescription);
      Frame::SynchedTextList secondStl = utf8->synchedText();
      CPPUNIT_ASSERT_EQUAL(2u, secondStl.size());
      CPPUNIT_ASSERT(secondStl[0].text == jpnFirst);
      CPPUNIT_ASSERT_EQUAL(384u, secondStl[0].time);
      CPPUNIT_ASSERT(secondStl[1].text == jpnSecond);
      CPPUNIT_ASSERT_EQUAL(768u, secondStl[1].time);
    }
  }
};

CPPUNIT_TEST_SUITE_REGISTRATION(TestSynchronizedLyricsFrame);
