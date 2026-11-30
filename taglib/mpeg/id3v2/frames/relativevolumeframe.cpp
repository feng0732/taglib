/***************************************************************************
    copyright            : (C) 2002 - 2008 by Scott Wheeler
    email                : wheeler@kde.org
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

#include "relativevolumeframe.h"

#include <cmath>
#include <limits>
#include <utility>

#include "id3v2tag.h"

using namespace TagLib;
using namespace ID3v2;

namespace
{
  /*!
   * Returns the channel type denoted by \a c, the channel byte of an RVA2
   * channel record, or Other if it denotes nothing.
   *
   * The byte comes from the file, and the range of the enumeration is only
   * 0..15, so the value cannot simply be cast.
   */
  RelativeVolumeFrame::ChannelType channelTypeFromByte(unsigned char c)
  {
    if(c <= RelativeVolumeFrame::Subwoofer)
      return static_cast<RelativeVolumeFrame::ChannelType>(c);

    return RelativeVolumeFrame::Other;
  }
} // namespace

// The relevant values of one channel.  The channel type is kept as the
// byte found in the file so that channel types not covered by the
// ChannelType enumeration do not lose their identity when the frame is
// rendered again.

struct ChannelData
{
  unsigned char channelType { 0 };
  short volumeAdjustment { 0 };
  RelativeVolumeFrame::PeakVolume peakVolume;
};

class RelativeVolumeFrame::RelativeVolumeFramePrivate
{
public:
  /*!
   * Returns the data of the last channel matching \a type, or null if
   * there is no such channel.  If a file contains multiple records for
   * the same channel, the last one is the effective one.
   */
  ChannelData *findChannel(RelativeVolumeFrame::ChannelType type)
  {
    ChannelData *result = nullptr;
    for(auto &channel : channels) {
      if(channelTypeFromByte(channel.channelType) == type)
        result = &channel;
    }
    return result;
  }

  const ChannelData *findChannel(RelativeVolumeFrame::ChannelType type) const
  {
    const ChannelData *result = nullptr;
    for(const auto &channel : channels) {
      if(channelTypeFromByte(channel.channelType) == type)
        result = &channel;
    }
    return result;
  }

  /*!
   * Returns the data of the channel matching \a type, appending a new
   * channel if there is none yet.
   */
  ChannelData &channel(RelativeVolumeFrame::ChannelType type)
  {
    if(ChannelData *found = findChannel(type))
      return *found;

    ChannelData newChannel;
    newChannel.channelType = static_cast<unsigned char>(type);
    channels.append(newChannel);
    return channels.back();
  }

  String identification;
  List<ChannelData> channels;
};

////////////////////////////////////////////////////////////////////////////////
// public members
////////////////////////////////////////////////////////////////////////////////

RelativeVolumeFrame::RelativeVolumeFrame() :
  Frame("RVA2"),
  d(std::make_unique<RelativeVolumeFramePrivate>())
{
}

RelativeVolumeFrame::RelativeVolumeFrame(const ByteVector &data) :
  Frame(data),
  d(std::make_unique<RelativeVolumeFramePrivate>())
{
  setData(data);
}

RelativeVolumeFrame::~RelativeVolumeFrame() = default;

String RelativeVolumeFrame::toString() const
{
  return d->identification;
}

List<RelativeVolumeFrame::ChannelType> RelativeVolumeFrame::channels() const
{
  List<ChannelType> l;

  for(const auto &channel : std::as_const(d->channels))
    l.append(channelTypeFromByte(channel.channelType));

  return l;
}

short RelativeVolumeFrame::volumeAdjustmentIndex(ChannelType type) const
{
  const ChannelData *channel = d->findChannel(type);
  return channel ? channel->volumeAdjustment : 0;
}

void RelativeVolumeFrame::setVolumeAdjustmentIndex(short index, ChannelType type)
{
  d->channel(type).volumeAdjustment = index;
}

float RelativeVolumeFrame::volumeAdjustment(ChannelType type) const
{
  const ChannelData *channel = d->findChannel(type);
  return channel ? static_cast<float>(channel->volumeAdjustment) / 512.0F : 0.0F;
}

void RelativeVolumeFrame::setVolumeAdjustment(float adjustment, ChannelType type)
{
  // Round the adjustment to the nearest index so that the stored value
  // expresses the requested adjustment as closely as possible, and clip
  // it to the range of the 16-bit signed index.  Values that cannot be
  // expressed at all (e.g. NaN) result in an index of 0.

  constexpr long minIndex = std::numeric_limits<short>::min();
  constexpr long maxIndex = std::numeric_limits<short>::max();

  const float scaled = adjustment * 512.0F;
  long index = 0;
  if(scaled <= static_cast<float>(minIndex))
    index = minIndex;
  else if(scaled >= static_cast<float>(maxIndex))
    index = maxIndex;
  else if(!std::isnan(scaled))
    index = std::lround(scaled);

  d->channel(type).volumeAdjustment = static_cast<short>(index);
}

RelativeVolumeFrame::PeakVolume RelativeVolumeFrame::peakVolume(ChannelType type) const
{
  const ChannelData *channel = d->findChannel(type);
  return channel ? channel->peakVolume : PeakVolume();
}

void RelativeVolumeFrame::setPeakVolume(const PeakVolume &peak, ChannelType type)
{
  d->channel(type).peakVolume = peak;
}

String RelativeVolumeFrame::identification() const
{
  return d->identification;
}

void RelativeVolumeFrame::setIdentification(const String &s)
{
  d->identification = s;
}

RelativeVolumeFrame *RelativeVolumeFrame::findByIdentification(const ID3v2::Tag *tag, const String &s) // static
{
  if(!tag)
    return nullptr;

  for(const auto &frame : std::as_const(tag->frameList("RVA2"))) {
    if(auto relativeVolumeFrame = dynamic_cast<RelativeVolumeFrame *>(frame);
       relativeVolumeFrame && relativeVolumeFrame->identification() == s)
      return relativeVolumeFrame;
  }

  return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// protected members
////////////////////////////////////////////////////////////////////////////////

void RelativeVolumeFrame::parseFields(const ByteVector &data)
{
  int pos = 0;
  d->identification = readStringField(data, String::Latin1, &pos);

  // Each channel is at least 4 bytes.  Trailing bytes that do not make up
  // a complete channel record are ignored.

  while(pos <= static_cast<int>(data.size()) - 4) {

    ChannelData channel;

    channel.channelType = static_cast<unsigned char>(data[pos]);
    pos += 1;

    channel.volumeAdjustment = data.toShort(static_cast<unsigned int>(pos));
    pos += 2;

    channel.peakVolume.bitsRepresentingPeak = data[pos];
    pos += 1;

    // If the peak volume bits are incomplete, the remaining bytes are
    // kept as they are, so that rendering the frame reproduces them.

    const int bytes = (channel.peakVolume.bitsRepresentingPeak + 7) / 8;
    channel.peakVolume.peakVolume = data.mid(pos, bytes);
    pos += bytes;

    d->channels.append(channel);
  }
}

ByteVector RelativeVolumeFrame::renderFields() const
{
  ByteVector data;

  data.append(d->identification.data(String::Latin1));
  data.append(textDelimiter(String::Latin1));

  for(const auto &channel : std::as_const(d->channels)) {
    data.append(static_cast<char>(channel.channelType));
    data.append(ByteVector::fromShort(channel.volumeAdjustment));
    data.append(static_cast<char>(channel.peakVolume.bitsRepresentingPeak));
    data.append(channel.peakVolume.peakVolume);
  }

  return data;
}

////////////////////////////////////////////////////////////////////////////////
// private members
////////////////////////////////////////////////////////////////////////////////

RelativeVolumeFrame::RelativeVolumeFrame(const ByteVector &data, Header *h) :
  Frame(h),
  d(std::make_unique<RelativeVolumeFramePrivate>())
{
  parseFields(fieldData(data));
}
