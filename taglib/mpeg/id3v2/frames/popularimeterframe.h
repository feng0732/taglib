/***************************************************************************
 *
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

#ifndef TAGLIB_POPULARIMETERFRAME_H
#define TAGLIB_POPULARIMETERFRAME_H

#include "taglib_export.h"
#include "id3v2frame.h"

namespace TagLib {

  namespace ID3v2 {

    //! An implementation of ID3v2 "popularimeter"

    /*!
     * This implements the ID3v2 popularimeter (POPM frame).  It consists of
     * an email, a rating and an optional counter.
     */

    class TAGLIB_EXPORT PopularimeterFrame : public Frame
    {
      friend class FrameFactory;

    public:
      /*!
       * Construct an empty popularimeter frame.
       */
      explicit PopularimeterFrame();

      /*!
       * Construct a popularimeter based on the data in \a data.
       */
      explicit PopularimeterFrame(const ByteVector &data);

      /*!
       * Destroys this PopularimeterFrame instance.
       */
      ~PopularimeterFrame() override;

      PopularimeterFrame(const PopularimeterFrame &) = delete;
      PopularimeterFrame &operator=(const PopularimeterFrame &) = delete;

      /*!
       * Returns the text of this popularimeter.
       *
       * \see text()
       */
      String toString() const override;

      /*!
       * Returns email, rating and counter.
       */
      StringList toStringList() const override;

      /*!
       * Returns the email.
       *
       * \see setEmail()
       */
      String email() const;

      /*!
       * Set the email.
       *
       * \see email()
       */
      void setEmail(const String &s);

      /*!
       * Returns the rating.
       *
       * \see setRating()
       */
      int rating() const;

      /*!
       * Set the rating.
       *
       * \see rating()
       */
      void setRating(int s);

      /*!
       * Returns the counter.
       *
       * The play counter is stored as a variable length unsigned integer.
       * A counter which does not fit into an unsigned int is saturated at
       * the largest value an unsigned int can hold.  Use counter64() to
       * obtain the exact value in that case.
       *
       * \see counter64()
       * \see setCounter()
       */
      unsigned int counter() const;

      /*!
       * Returns the counter without a 32-bit limit.
       *
       * A counter which does not even fit into 64 bits is saturated at the
       * largest value an unsigned long long can hold.
       *
       * \see counter()
       * \see setCounter64()
       */
      unsigned long long counter64() const;

      /*!
       * Set the counter.
       *
       * This replaces the complete counter value, including a previously
       * stored larger one.  Values which do not fit into an unsigned int
       * have to be set with setCounter64(); the parameter type makes it
       * impossible to pass a wider value to this method.
       *
       * \see counter()
       * \see setCounter64()
       */
      void setCounter(unsigned int s);

      /*!
       * Set the counter without a 32-bit limit.
       *
       * The value is stored losslessly and, when the frame is rendered, is
       * written as a variable length counter using as many bytes as needed.
       *
       * \see counter64()
       * \see setCounter()
       */
      void setCounter64(unsigned long long s);

      /*!
       * Searches for a popularimeter frame with the email address \a email
       * in \a tag and returns a pointer to it.  If no frame with a matching
       * email address is found, null is returned.
       *
       * A tag may contain more than one popularimeter frame, one for each
       * rating service, and the email address identifies the service.  This
       * makes it possible to edit the play counter of a single service
       * without changing the rating or the data of the other services:
       *
       * \code
       * if(auto *frame = TagLib::ID3v2::PopularimeterFrame::findByEmail(tag, "service@example.com")) {
       *   frame->setCounter64(frame->counter64() + 1);
       * }
       * \endcode
       *
       * The email address is compared literally, as stored in the frame.
       *
       * \see email()
       */
      static PopularimeterFrame *findByEmail(const Tag *tag, const String &email);

    protected:
      // Reimplementations.

      void parseFields(const ByteVector &data) override;
      ByteVector renderFields() const override;

    private:
      /*!
       * The constructor used by the FrameFactory.
       */
      PopularimeterFrame(const ByteVector &data, Header *h);

      class PopularimeterFramePrivate;
      TAGLIB_MSVC_SUPPRESS_WARNING_NEEDS_TO_HAVE_DLL_INTERFACE
      std::unique_ptr<PopularimeterFramePrivate> d;
    };

  }  // namespace ID3v2
}  // namespace TagLib
#endif
