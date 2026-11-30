/***************************************************************************
    copyright            : (C) 2008 by Lukas Lalinsky
    email                : lalinsky@gmail.com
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

#include "popularimeterframe.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "id3v2tag.h"
#include "tstringlist.h"

using namespace TagLib;
using namespace ID3v2;

namespace
{
  /*!
   * Returns the value denoted by \a data, the bytes of a variable length
   * popularimeter play counter, with the most significant byte first.
   *
   * Counters which do not fit into an unsigned long long are saturated at
   * the largest representable value.  Leading zero bytes never saturate,
   * so a zero padded counter keeps its exact value.
   */
  unsigned long long counterValue(const ByteVector &data)
  {
    const unsigned int size = data.size();
    if(size == 0)
      return 0;

    // Only the last 8 bytes contribute to the value; any nonzero byte in
    // front of them makes the counter exceed 64 bits.
    const unsigned int start = size > 8 ? size - 8 : 0;
    for(unsigned int i = 0; i < start; ++i) {
      if(data[i] != 0)
        return std::numeric_limits<unsigned long long>::max();
    }

    unsigned long long value = 0;
    for(unsigned int i = start; i < size; ++i)
      value = (value << 8) | static_cast<unsigned char>(data[i]);
    return value;
  }

  /*!
   * Returns \a value rendered as a big endian variable length play counter.
   *
   * At least four bytes are written, which is the fixed width used by
   * earlier versions of TagLib, so that counters fitting into 32 bits keep
   * their previous representation.  Larger counters use as many bytes as
   * needed to express the value exactly.
   */
  ByteVector renderCounter(unsigned long long value)
  {
    unsigned int bytes = 4;
    while(bytes < 8 && (value >> (bytes * 8)) != 0)
      ++bytes;

    ByteVector data;
    for(unsigned int i = bytes; i > 0; --i)
      data.append(static_cast<char>((value >> ((i - 1) * 8)) & 0xFF));
    return data;
  }
}  // namespace

class PopularimeterFrame::PopularimeterFramePrivate
{
public:
  String email;
  int rating { 0 };

  /*!
   * The value of the play counter, saturated at 64 bits.
   */
  unsigned long long counter { 0 };

  /*!
   * The play counter as it was found in the frame, or empty if the frame
   * had no counter.  It is kept so that a counter which does not fit into
   * 64 bits, as well as its original width, survives a render without
   * being changed.
   */
  ByteVector counterData;

  /*!
   * Whether the counter was changed with setCounter() or setCounter64(),
   * in which case it is rendered from counter rather than from
   * counterData.
   */
  bool counterModified { false };
};

////////////////////////////////////////////////////////////////////////////////
// public members
////////////////////////////////////////////////////////////////////////////////

PopularimeterFrame::PopularimeterFrame() :
  Frame("POPM"),
  d(std::make_unique<PopularimeterFramePrivate>())
{
}

PopularimeterFrame::PopularimeterFrame(const ByteVector &data) :
  Frame(data),
  d(std::make_unique<PopularimeterFramePrivate>())
{
  setData(data);
}

PopularimeterFrame::~PopularimeterFrame() = default;

String PopularimeterFrame::toString() const
{
  return d->email + " rating=" + String::number(d->rating) + " counter=" + String::fromULongLong(d->counter);
}

StringList PopularimeterFrame::toStringList() const
{
  return {d->email, String::number(d->rating), String::fromULongLong(d->counter)};
}

String PopularimeterFrame::email() const
{
  return d->email;
}

void PopularimeterFrame::setEmail(const String &s)
{
  d->email = s;
}

int PopularimeterFrame::rating() const
{
  return d->rating;
}

void PopularimeterFrame::setRating(int s)
{
  d->rating = s;
}

unsigned int PopularimeterFrame::counter() const
{
  return static_cast<unsigned int>(
    std::min<unsigned long long>(d->counter, std::numeric_limits<unsigned int>::max()));
}

unsigned long long PopularimeterFrame::counter64() const
{
  return d->counter;
}

void PopularimeterFrame::setCounter(unsigned int s)
{
  // The fixed width setter keeps the historical four byte representation.
  d->counter = s;
  d->counterData.clear();
  d->counterModified = true;
}

void PopularimeterFrame::setCounter64(unsigned long long s)
{
  d->counter = s;
  d->counterData.clear();
  d->counterModified = true;
}

PopularimeterFrame *PopularimeterFrame::findByEmail(const ID3v2::Tag *tag, const String &email) // static
{
  if(!tag)
    return nullptr;

  for(const auto &frame : std::as_const(tag->frameList("POPM"))) {
    if(auto popularimeterFrame = dynamic_cast<PopularimeterFrame *>(frame);
       popularimeterFrame && popularimeterFrame->email() == email)
      return popularimeterFrame;
  }

  return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// protected members
////////////////////////////////////////////////////////////////////////////////

void PopularimeterFrame::parseFields(const ByteVector &data)
{
  const int size = static_cast<int>(data.size());
  int pos = 0;

  d->email = readStringField(data, String::Latin1, &pos);

  d->rating = 0;
  d->counter = 0;
  d->counterData.clear();
  d->counterModified = false;

  if(pos < size) {
    d->rating = static_cast<unsigned char>(data[pos++]);
    if(pos < size) {
      // The play counter is a variable length unsigned integer.  Its bytes
      // are kept as they are so that a counter which cannot be represented
      // in 64 bits, and its original width, survive a render unchanged.
      d->counterData = data.mid(static_cast<unsigned int>(pos));
      d->counter = counterValue(d->counterData);
    }
  }
}

ByteVector PopularimeterFrame::renderFields() const
{
  ByteVector data;

  data.append(d->email.data(String::Latin1));
  data.append(textDelimiter(String::Latin1));
  data.append(static_cast<char>(d->rating));
  if(d->counterModified)
    data.append(renderCounter(d->counter));
  else if(!d->counterData.isEmpty())
    data.append(d->counterData);
  else
    data.append(renderCounter(d->counter));

  return data;
}

////////////////////////////////////////////////////////////////////////////////
// private members
////////////////////////////////////////////////////////////////////////////////

PopularimeterFrame::PopularimeterFrame(const ByteVector &data, Header *h) :
  Frame(h),
  d(std::make_unique<PopularimeterFramePrivate>())
{
  parseFields(fieldData(data));
}
