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

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <modules/globebrowsing/src/basictypes.h>
#include <modules/globebrowsing/src/geodeticpatch.h>
#include <modules/globebrowsing/src/tileindex.h>
#include <openspace/glm.h>
#include <openspace/util/geodetic.h>
#include <cmath>

using namespace openspace;
using Catch::Matchers::WithinAbs;

TEST_CASE("LatLonPatch: findCenterControlPoint", "[latlonpatch]") {
    const GeodeticPatch patch(0, 0, glm::pi<float>() / 4.f, glm::pi<float>() / 4.f);
}

TEST_CASE("LatLonPatch: Find Closest Corner", "[latlonpatch]") {
    constexpr float piOver4 = glm::pi<float>() / 4.f;
    const Geodetic2 halfSize { piOver4, piOver4 };
    const Geodetic2 center { 0, 0 };
    const GeodeticPatch patch(center, halfSize);

    constexpr float piOver3 = glm::pi<float>() / 3.f;
    const Geodetic2 point { piOver3, piOver3 };

    const Geodetic2 closestCorner = patch.closestCorner(point);
    const Geodetic2 northEastCorner = patch.corner(NORTH_EAST);

    CHECK(closestCorner.lat == northEastCorner.lat);
    CHECK(closestCorner.lon == northEastCorner.lon);
}

TEST_CASE("LatLonPatch: Find Closest Corner 2", "[latlonpatch]") {
    constexpr float piOver6 = glm::pi<float>() / 4.f;

    const Geodetic2 halfSize { 1.1 * piOver6, 1.1 * piOver6 };
    const Geodetic2 center { piOver6, piOver6 };
    const GeodeticPatch patch(center, halfSize);

    constexpr Geodetic2 Point { 0, 0 };

    const Geodetic2 closestCorner = patch.closestCorner(Point);
    const Geodetic2 expectedCorner = patch.corner(SOUTH_WEST);

    CHECK(closestCorner.lat == expectedCorner.lat);
    CHECK(closestCorner.lon == expectedCorner.lon);
}

TEST_CASE("LatLonPatch: UV transform for whole globe", "[latlonpatch]") {
    // An extent covering the entire globe has to divide the image evenly among the tiles
    const GeodeticPatch globe(0.0, 0.0, glm::half_pi<double>(), glm::pi<double>());

    constexpr uint8_t Level = 3;
    constexpr uint32_t NTilesX = 8;
    constexpr uint32_t NTilesY = 4;
    for (uint32_t y = 0; y < NTilesY; y++) {
        for (uint32_t x = 0; x < NTilesX; x++) {
            const TileUvTransform t = uvTransformForExtent(
                globe,
                TileIndex(x, y, Level)
            );
            CHECK_THAT(t.uvScale.x, WithinAbs(1.0 / NTilesX, 1e-6));
            CHECK_THAT(t.uvScale.y, WithinAbs(1.0 / NTilesY, 1e-6));
            CHECK_THAT(t.uvOffset.x, WithinAbs(x / 8.0, 1e-6));
            CHECK_THAT(t.uvOffset.y, WithinAbs((NTilesY - y - 1) / 4.0, 1e-6));
        }
    }
}

TEST_CASE("LatLonPatch: UV transform for regional extent", "[latlonpatch]") {
    // Longitude [-90, 0], latitude [0, 45]
    const GeodeticPatch extent(
        glm::radians(22.5),
        glm::radians(-45.0),
        glm::radians(22.5),
        glm::radians(45.0)
    );

    // Longitude [-45, 0], latitude [0, 45]; the eastern half of the extent
    const TileUvTransform inside = uvTransformForExtent(extent, TileIndex(3, 1, 3));
    CHECK_THAT(inside.uvScale.x, WithinAbs(0.5, 1e-6));
    CHECK_THAT(inside.uvScale.y, WithinAbs(1.0, 1e-6));
    CHECK_THAT(inside.uvOffset.x, WithinAbs(0.5, 1e-6));
    CHECK_THAT(inside.uvOffset.y, WithinAbs(0.0, 1e-6));

    // Longitude [0, 45], latitude [-45, 0]; touches the southeastern corner
    const TileUvTransform outside = uvTransformForExtent(extent, TileIndex(4, 2, 3));
    CHECK_THAT(outside.uvOffset.x, WithinAbs(1.0, 1e-6));
    CHECK_THAT(outside.uvOffset.y, WithinAbs(-1.0, 1e-6));
}

TEST_CASE("LatLonPatch: UV transform across the antimeridian", "[latlonpatch]") {
    // Longitude [135, 225], latitude [0, 45]
    const GeodeticPatch extent(
        glm::radians(22.5),
        glm::radians(180.0),
        glm::radians(22.5),
        glm::radians(45.0)
    );

    // Longitude [135, 180]
    const TileUvTransform west = uvTransformForExtent(extent, TileIndex(7, 1, 3));
    CHECK_THAT(west.uvOffset.x, WithinAbs(0.0, 1e-6));
    CHECK_THAT(west.uvScale.x, WithinAbs(0.5, 1e-6));

    // Longitude [-180, -135], which is the same as [180, 225]
    const TileUvTransform east = uvTransformForExtent(extent, TileIndex(0, 1, 3));
    CHECK_THAT(east.uvOffset.x, WithinAbs(0.5, 1e-6));
    CHECK_THAT(east.uvScale.x, WithinAbs(0.5, 1e-6));
}

TEST_CASE("LatLonPatch: Mercator texture coordinate", "[latlonpatch]") {
    // Longitude [-93, -73], latitude [23, 39]
    const GeodeticPatch extent(
        glm::radians(31.0),
        glm::radians(-83.0),
        glm::radians(8.0),
        glm::radians(10.0)
    );

    CHECK_THAT(
        mercatorTextureCoordinate(extent, extent.minLat()),
        WithinAbs(0.0, 1e-12)
    );
    CHECK_THAT(
        mercatorTextureCoordinate(extent, extent.maxLat()),
        WithinAbs(1.0, 1e-12)
    );

    // Compare against the definition of the Mercator projection
    auto mercator = [](double lat) { return std::asinh(std::tan(glm::radians(lat))); };
    for (const double lat : { 25.0, 31.0, 35.0, 38.0 }) {
        const double expected =
            (mercator(lat) - mercator(23.0)) / (mercator(39.0) - mercator(23.0));
        CHECK_THAT(
            mercatorTextureCoordinate(extent, glm::radians(lat)),
            WithinAbs(expected, 1e-12)
        );
    }

    // North of the equator, the southern half of the area takes up less than half of the
    // image
    CHECK(mercatorTextureCoordinate(extent, extent.center().lat) < 0.5);
}

TEST_CASE("LatLonPatch: Mercator texture coordinate at equator", "[latlonpatch]") {
    const GeodeticPatch extent(0.0, 0.0, glm::radians(85.0), glm::pi<double>());

    CHECK_THAT(mercatorTextureCoordinate(extent, 0.0), WithinAbs(0.5, 1e-12));
    const double north = mercatorTextureCoordinate(extent, glm::radians(60.0));
    const double south = mercatorTextureCoordinate(extent, glm::radians(-60.0));
    CHECK_THAT(north + south, WithinAbs(1.0, 1e-12));
}
