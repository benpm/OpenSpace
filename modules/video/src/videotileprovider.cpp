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

#include <modules/video/include/videotileprovider.h>

#include <openspace/documentation/documentation.h>
#include <openspace/format.h>
#include <openspace/logging/logmanager.h>
#include <openspace/misc/dictionary.h>
#include <openspace/misc/profiling.h>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace {
    using namespace openspace;

    constexpr std::string_view _loggerCat = "VideoTileProvider";

    constexpr DVec4PropertyInfo ExtentInfo = {
        .identifier = "Extent",
        .name = "Extent",
        .description = "The area of the globe that is covered by the video, given as the "
            "west, south, east, and north edges in degrees. The video has to be in an "
            "equirectangular projection. Everything outside of this area is transparent. "
            "For an area that crosses the antimeridian, use an east value that is larger "
            "than 180.",
        .visibility = Visibility::AdvancedUser,
        .defaults = {
            .value = glm::dvec4(-180.0, -90.0, 180.0, 90.0),
            .minMax = {
                glm::dvec4(-360.0, -90.0, -360.0, -90.0),
                glm::dvec4(360.0, 90.0, 360.0, 90.0)
            }
        }
    };

    // Returns the patch for the `extent`, which contains the west, south, east, and north
    // edges in degrees, or `std::nullopt` if these do not describe a valid area
    std::optional<GeodeticPatch> patchFromExtent(const glm::dvec4& extent) {
        const double west = extent.x;
        const double south = extent.y;
        const double east = extent.z;
        const double north = extent.w;

        const bool isLonValid =
            west >= -360.0 && east <= 360.0 && west < east && east - west <= 360.0;
        const bool isLatValid = south >= -90.0 && north <= 90.0 && south < north;
        if (!isLonValid || !isLatValid) {
            return std::nullopt;
        }

        return GeodeticPatch(
            glm::radians((south + north) / 2.0),
            glm::radians((west + east) / 2.0),
            glm::radians((north - south) / 2.0),
            glm::radians((east - west) / 2.0)
        );
    }

    // Renders a video on the globe.
    //
    // The video can either be played back based on a given simulation time
    // (`PlaybackMode` MapToSimulationTime) or through the user interface (for
    // `PlaybackMode` RealTimeLoop). It is also possible to control whether the video
    // should loop or just be played once.
    //
    // By default, the video covers the entire globe. If an `Extent` is specified, the
    // video only covers that part of the globe and the layers below are visible outside
    // of it.
    //
    // Note that, unless playback is mapped to simulation time, the video must be started
    // manually via the user interface.
    struct [[codegen::Dictionary(VideoTileProvider)]] Parameters {
        // The area of the globe that is covered by the video, given as the west, south,
        // east, and north edges in degrees. The video has to be in an equirectangular
        // projection. For an area that crosses the antimeridian, use an east value that
        // is larger than 180. If this value is not specified, the video covers the entire
        // globe.
        std::optional<glm::dvec4> extent [[codegen::Info(ExtentInfo)]];
    };
} // namespace
#include "videotileprovider_codegen.cpp"

namespace openspace {

Documentation VideoTileProvider::Documentation() {
    return codegen::doc<Parameters>(
        "video_tileprovider_video",
        VideoPlayer::Documentation()
    );
}

VideoTileProvider::VideoTileProvider(const Dictionary& dictionary)
    : _extent(ExtentInfo)
    , _videoPlayer(dictionary)
{
    ZoneScoped;

    const Parameters p = codegen::bake<Parameters>(dictionary);

    if (p.extent.has_value()) {
        _extentPatch = patchFromExtent(*p.extent);
        if (!_extentPatch.has_value()) {
            throw RuntimeError(std::format(
                "Invalid extent ({}, {}, {}, {}) for video tile layer. The values must "
                "be west, south, east, and north in degrees, with west < east and "
                "south < north",
                p.extent->x, p.extent->y, p.extent->z, p.extent->w
            ));
        }

        _extent = *p.extent;
        _extent.onChange([this]() {
            const std::optional<GeodeticPatch> patch = patchFromExtent(_extent);
            if (patch.has_value()) {
                _extentPatch = patch;
            }
            else {
                // Invalid values are expected while the edges are changed one at a time
                LWARNING("Ignoring extent; west < east and south < north required");
            }
        });
        addProperty(_extent);

        _videoPlayer.setTransparentBorder(true);
    }

    // The placement on the globe is only determined by the extent, so the shape of the
    // pixels that is stored in the video must not have an effect
    _videoPlayer.setFillTexture(true);

    addPropertySubOwner(_videoPlayer);
}

Tile VideoTileProvider::tile(const TileIndex& tileIndex) {
    ZoneScoped;

    if (!_videoPlayer.isInitialized()) {
        return Tile();
    }

    // Always check that our framebuffer is ok
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        LINFO("Framebuffer is not complete");
    }

    // For now, don't use the cache as we're trying to debug the problem with playback
    const uint64_t hash = tileIndex.hashKey();
    auto foundTile = _tileCache.find(hash);
    const bool textureChanged = foundTile != _tileCache.end() &&
        foundTile->second.texture != _videoPlayer.frameTexture().get();

    if (foundTile == _tileCache.end() || textureChanged) {
        _tileCache[hash] = Tile {
            _videoPlayer.frameTexture().get(),
            std::nullopt,
            Tile::Status::OK
        };
    }
    return _tileCache[hash];
}

Tile::Status VideoTileProvider::tileStatus(const TileIndex& tileIndex) {
    if (tileIndex.level > maxLevel()) {
        return Tile::Status::OutOfRange;
    }
    else if (_tileIsReady) {
        return Tile::Status::OK;
    }
    else {
        return Tile::Status::Unavailable;
    }
}

TileDepthTransform VideoTileProvider::depthTransform() {
    return { 0.f, 1.f };
}

void VideoTileProvider::update() {
    _videoPlayer.update();
}

void VideoTileProvider::reset() {
    _videoPlayer.reload();
}

ChunkTile VideoTileProvider::chunkTile(TileIndex tileIndex, int parents, int maxParents) {
    constexpr auto ascendToParent = [](TileIndex& ti, TileUvTransform&) {
        ti.level--;
    };

    if (_extentPatch.has_value()) {
        TileUvTransform uvTransform = uvTransformForExtent(*_extentPatch, tileIndex);
        return traverseTree(tileIndex, parents, maxParents, ascendToParent, uvTransform);
    }

    const glm::vec2 nTiles = {
        std::pow(2, tileIndex.level),
        std::pow(2, tileIndex.level - 1)
    };
    const glm::vec2 ratios = glm::vec2(1.f / nTiles.x, 1.f / nTiles.y);
    const float offsetX = ratios.x * static_cast<float>(tileIndex.x);
    // The tiles on the y-axis should be traversed backwards
    const float offsetY = ratios.y * (nTiles.y - static_cast<float>(tileIndex.y) - 1.f);

    TileUvTransform uvTransform = { glm::vec2(offsetX, offsetY), ratios };

    return traverseTree(tileIndex, parents, maxParents, ascendToParent, uvTransform);
}

int VideoTileProvider::minLevel() {
    return 1;
}

int VideoTileProvider::maxLevel() {
    // This is the level where above the tile is marked as unavailable and is no longer
    // displayed. Since we want to display the tiles at all times we set the max level
    return 1337;
}

float VideoTileProvider::noDataValueAsFloat() {
    return std::numeric_limits<float>::min();
}

void VideoTileProvider::internalInitialize() {
    _videoPlayer.initialize();
}

void VideoTileProvider::internalDeinitialize() {
    _videoPlayer.destroy();
}

} // namespace openspace
