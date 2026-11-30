/**************************************************************************
    copyright            : (C) 2005-2007 by Lukáš Lalinský
    email                : lalinsky@gmail.com
 **************************************************************************/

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

#ifndef TAGLIB_ASFTAG_H
#define TAGLIB_ASFTAG_H

#include "tlist.h"
#include "tmap.h"
#include "taglib_export.h"
#include "tag.h"
#include "asfattribute.h"

namespace TagLib {

  namespace ASF {

    using AttributeList = List<Attribute>;
    using AttributeListMap = Map<String, AttributeList>;

    //! An implementation of ASF (WMA) tags

    class TAGLIB_EXPORT Tag : public TagLib::Tag {

      friend class File;

    public:

      Tag();

      ~Tag() override;

      Tag(const Tag &) = delete;
      Tag &operator=(const Tag &) = delete;

      /*!
       * Returns the track name.
       */
      String title() const override;

      /*!
       * Returns the artist name.
       */
      String artist() const override;

      /*!
       * Returns the album name; if no album name is present in the tag
       * an empty string will be returned.
       */
      String album() const override;

      /*!
       * Returns the track comment.
       */
      String comment() const override;

      /*!
       * Returns the genre name; if no genre is present in the tag an empty string
       * will be returned.
       */
      String genre() const override;

      /*!
       * Returns the rating.
       */
      virtual String rating() const;

      /*!
       * Returns the copyright information; if no copyright information is
       * present in the tag an empty string will be returned.
       */
      virtual String copyright() const;

      /*!
       * Returns the year; if there is no year set, this will return 0.
       */
      unsigned int year() const override;

      /*!
       * Returns the track number; if there is no track number set, this will
       * return 0.
       */
      unsigned int track() const override;

      /*!
       * Sets the title to \a value.
       */
      void setTitle(const String &value) override;

      /*!
       * Sets the artist to \a value.
       */
      void setArtist(const String &value) override;

      /*!
       * Sets the album to \a value.  If \a value is an empty string then this value will be
       * cleared.
       */
      void setAlbum(const String &value) override;

      /*!
       * Sets the comment to \a value.
       */
      void setComment(const String &value) override;

      /*!
       * Sets the rating to \a value.
       */
      virtual void setRating(const String &value);

      /*!
       * Sets the copyright to \a value.
       */
      virtual void setCopyright(const String &value);

      /*!
       * Sets the genre to \a value.
       */
      void setGenre(const String &value) override;

      /*!
       * Sets the year to \a value.  If \a value is 0 then this value will be cleared.
       */
      void setYear(unsigned int value) override;

      /*!
       * Sets the track to \a value.  If \a value is 0 then this value will be cleared.
       */
      void setTrack(unsigned int value) override;

      /*!
       * Returns \c true if the tag does not contain any data.  This should be
       * reimplemented in subclasses that provide more than the basic tagging
       * abilities in this class.
       */
      bool isEmpty() const override;

      /*!
       * \warning You should not modify this data structure directly, instead
       * use attributeListMap() const, contains(), removeItem(),
       * attribute(), setAttribute(), addAttribute().
       */
      AttributeListMap &attributeListMap();

      /*!
       * Returns a reference to the item list map.  This is an AttributeListMap of
       * all of the items in the tag.
       */
      const AttributeListMap &attributeListMap() const;

      /*!
       * \return \c true if a value for \a key is currently set.
       */
      bool contains(const String &key) const;

      /*!
       * Removes the \a key attribute from the tag
       */
      void removeItem(const String &key);

      /*!
       * \return The list of values for the key \a name, or an empty list if no
       * values have been set.
       *
       * Attributes sharing the same \a name can belong to different streams and
       * languages; this overload returns all of them regardless of their stream
       * and language.  Use the overload taking a stream number and a language
       * index to select a specific descriptor.
       */
      AttributeList attribute(const String &name) const;

      /*!
       * Selects descriptors by name, stream number and language.
       *
       * In ASF a single attribute name may occur more than once: every
       * occurrence is associated with a stream number and a language index.
       * A \a stream of 0 selects the file-wide (global) descriptor, i.e. one
       * that is not tied to any audio stream; a non-zero \a stream selects the
       * descriptor belonging to that audio stream.  \a language is the ASF
       * language list index; 0 means the default language / no specific
       * language.  The existing attribute(const String &) overload ignores
       * these coordinates and returns every descriptor carrying \a name.
       *
       * \return The attributes named \a name whose stream number equals
       * \a stream and whose language index equals \a language.  The returned
       * objects keep their original value type (see
       * Attribute::AttributeTypes) and their stream/language association.
       * An empty list is returned if nothing matches; nothing is modified.
       */
      AttributeList attribute(const String &name, int stream,
                              int language) const;

      /*!
       * Sets the \a name attribute to the value of \a attribute. If an attribute
       * with the \a name is already present, it will be replaced.
       */
      void setAttribute(const String &name, const Attribute &attribute);

      /*!
       * Sets multiple \a values to the key \a name.
       */
      void setAttribute(const String &name, const AttributeList &values);

      /*!
       * Replaces one specific descriptor without touching any other version.
       *
       * The descriptor to replace is identified by the triple
       * (\a name, \a stream, \a language), using the same coordinate meaning as
       * attribute(const String &, int, int) const.  \a attribute supplies the
       * new value; its value type (Attribute::AttributeTypes) is written
       * unchanged, and its stream number and language index are set to
       * \a stream and \a language so the replacement stays associated with the
       * same audio stream and language.  Descriptors sharing \a name but
       * belonging to other streams or languages, as well as all other
       * attributes, are left untouched.
       *
       * \return \c true if exactly one descriptor matched and was replaced.
       * If no descriptor matches, or the coordinates do not identify a unique
       * descriptor, the tag is not modified at all and \c false is returned;
       * the number, contents and value types of all other descriptors remain
       * unchanged.
       */
      bool setAttribute(const String &name, int stream, int language,
                        const Attribute &attribute);

      /*!
       * Removes the single descriptor identified by (\a name, \a stream,
       * \a language).
       *
       * The coordinate meaning is the same as in
       * attribute(const String &, int, int) const: a \a stream of 0 denotes
       * the file-wide (global) descriptor rather than a descriptor of a
       * particular audio stream, and \a language is the ASF language list
       * index.  Only the uniquely matching descriptor is removed; every other
       * descriptor of the same name and all unrelated attributes are kept.
       *
       * \return \c true if exactly one descriptor matched and was removed.
       * If there is no such descriptor, or the coordinates are ambiguous, the
       * tag is left unchanged and \c false is returned.
       */
      bool removeItem(const String &name, int stream, int language);

      /*!
       * Sets the \a name attribute to the value of \a attribute. If an attribute
       * with the \a name is already present, it will be added to the list.
       */
      void addAttribute(const String &name, const Attribute &attribute);

      PropertyMap properties() const override;
      void removeUnsupportedProperties(const StringList &props) override;
      PropertyMap setProperties(const PropertyMap &props) override;

      StringList complexPropertyKeys() const override;
      List<VariantMap> complexProperties(const String &key) const override;
      bool setComplexProperties(const String &key, const List<VariantMap> &value) override;

    private:

      class TagPrivate;
      TAGLIB_MSVC_SUPPRESS_WARNING_NEEDS_TO_HAVE_DLL_INTERFACE
      std::unique_ptr<TagPrivate> d;
    };
  }  // namespace ASF
}  // namespace TagLib
#endif
