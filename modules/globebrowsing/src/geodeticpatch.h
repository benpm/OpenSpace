/*****************************************************************************************
 *                                                                                       *
 * OpenSpace                                                                             *
 *                                                                                       *
 * Copyright (c) 2014-2026                                                               *
 *                                                                                       *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this  *
 * software and associated documentation files (the "Software"), to deal in the Software *
 * without restriction, including without limitation the rights to use, copy, modify,    *
 * merge, publish, distribute, sublicense, and/or sell copies of the Software, and to    *
 * permit persons to whom the Software is furnished to do so, subject to the following   *
 * conditions:                                                                           *
 *                                                                                       *
 * The above copyright notice and this permission notice shall be included in all copies *
 * or substantial portions of the Software.                                              *
 *                                                                                       *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,   *
 * INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A         *
 * PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT    *
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF  *
 * CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  *
 * OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                                         *
 ****************************************************************************************/

#ifndef __OPENSPACE_MODULE_GLOBEBROWSING___GEODETICPATCH___H__
#define __OPENSPACE_MODULE_GLOBEBROWSING___GEODETICPATCH___H__

#include <modules/globebrowsing/src/basictypes.h>
#include <openspace/util/geodetic.h>

namespace openspace {

struct TileIndex;

class GeodeticPatch {
public:
    GeodeticPatch(double centerLat, double centerLon, double halfSizeLat,
        double halfSizeLon);

    GeodeticPatch(const Geodetic2& center, const Geodetic2& halfSize);

    GeodeticPatch(const GeodeticPatch& patch) = default;

    explicit GeodeticPatch(const TileIndex& tileIndex);

    void setCenter(Geodetic2 center);
    void setHalfSize(Geodetic2 halfSize);

    /**
     * Returns the latitude boundary which is closest to the equator.
     */
    double edgeLatitudeNearestEquator() const;

    /**
     * Returns `true` if the center above the equator.
     */
    bool isNorthern() const;

    Geodetic2 corner(Quad q) const;

    double minLat() const;
    double maxLat() const;
    double minLon() const;
    double maxLon() const;

    /**
     * Returns `true` if the specified coordinate is contained within the patch.
     */
    bool contains(const Geodetic2& p) const;

    /**
     * Clamps a point to the patch region.
     */
    Geodetic2 clamp(const Geodetic2& p) const;

    /**
     * Returns the corner of the patch that is closest to the given point p.
     */
    Geodetic2 closestCorner(const Geodetic2& p) const;

    /**
     * Returns a point on the patch that minimizes the great-circle distance to the given
     * point p.
     */
    Geodetic2 closestPoint(const Geodetic2& p) const;

    /**
     * Returns the minimum tile level of the patch (based on largest side).
     */
    double minimumTileLevel() const;

    /**
     * Returns the maximum level of the patch (based on smallest side).
     */
    double maximumTileLevel() const;

    const Geodetic2& center() const;
    const Geodetic2& halfSize() const;
    Geodetic2 size() const;

private:
    Geodetic2 _center;
    Geodetic2 _halfSize;
};

/**
 * Returns the transformation from the texture coordinates of a tile to those of an image
 * in an equirectangular projection that exactly covers the \p extent. The coordinate
 * (0, 0) is the southwest corner in both cases. Everything outside of the \p extent is
 * mapped to texture coordinates outside of [0, 1].
 *
 * The \p extent can cross the antimeridian, in which case the tile is placed at the
 * longitude that is closest to the center of the \p extent.
 *
 * \param extent The area that is covered by the image
 * \param tileIndex The tile for which to calculate the transformation
 * \return The transformation from tile to image texture coordinates
 *
 * \pre The size of the \p extent must be positive in both directions
 */
TileUvTransform uvTransformForExtent(const GeodeticPatch& extent,
    const TileIndex& tileIndex);

/**
 * Returns the vertical position of the latitude \p lat in an image in a Mercator
 * projection that exactly covers the \p extent. 0 is the southern edge of the image and 1
 * is the northern edge.
 *
 * \param extent The area that is covered by the image
 * \param lat The latitude in radians
 * \return The vertical texture coordinate of the latitude
 *
 * \pre The \p extent must have a positive size and must not contain a pole
 */
double mercatorTextureCoordinate(const GeodeticPatch& extent, double lat);

} // namespace openspace

#endif // __OPENSPACE_MODULE_GLOBEBROWSING___GEODETICPATCH___H__
