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
#include <openspace/engine/globals.h>
#include <openspace/filesystem/filesystem.h>
#include <openspace/format.h>
#include <openspace/logging/logmanager.h>
#include <openspace/misc/dictionary.h>
#include <openspace/misc/profiling.h>
#include <openspace/opengl/framebufferobject.h>
#include <openspace/opengl/openglstatecache.h>
#include <openspace/opengl/programobject.h>
#include <openspace/opengl/texture.h>
#include <openspace/opengl/textureunit.h>
#include <openspace/rendering/renderengine.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace {
    using namespace openspace;

    constexpr std::string_view _loggerCat = "VideoTileProvider";

    enum class Projection {
        Equirectangular = 0,
        Mercator
    };

    // The highest latitude in degrees of a square Mercator map of the entire globe, which
    // is the limit that is used by web maps
    constexpr double MaxMercatorLatitude = 85.06;

    constexpr DVec4PropertyInfo ExtentInfo = {
        .identifier = "Extent",
        .name = "Extent",
        .description = "The area of the globe that is covered by the video, given as the "
            "west, south, east, and north edges in degrees. If a part of the video is "
            "selected with the 'Crop', these are the edges of that part. Everything "
            "outside of this area is transparent. For an area that crosses the "
            "antimeridian, use an east value that is larger than 180.",
        .visibility = Visibility::AdvancedUser,
        .defaults = {
            .value = glm::dvec4(-180.0, -90.0, 180.0, 90.0),
            .minMax = {
                glm::dvec4(-360.0, -90.0, -360.0, -90.0),
                glm::dvec4(360.0, 90.0, 360.0, 90.0)
            }
        }
    };

    constexpr DVec4PropertyInfo CropInfo = {
        .identifier = "Crop",
        .name = "Crop",
        .description = "The part of the video that contains the map, given as the left, "
            "top, right, and bottom edges in pixels, measured from the top left corner "
            "of the video. Everything else in the video, for example a title or a "
            "margin, is not shown. If all values are 0, the entire video is used.",
        .visibility = Visibility::AdvancedUser,
        .defaults = {
            .value = glm::dvec4(0.0),
            .minMax = { glm::dvec4(0.0), glm::dvec4(16384.0) }
        }
    };

    constexpr OptionPropertyInfo ProjectionInfo = {
        .identifier = "Projection",
        .name = "Projection",
        .description = "The map projection that is used in the video. A video in a "
            "Mercator projection is converted while it is playing.",
        .visibility = Visibility::AdvancedUser
    };

    // Returns `true` if the `crop`, which contains the left, top, right, and bottom edges
    // in pixels, describes a valid area
    bool isValidCrop(const glm::dvec4& crop) {
        return crop.x >= 0.0 && crop.y >= 0.0 && crop.x < crop.z && crop.y < crop.w;
    }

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
    // of it. In that case, the map can also be only a part of the video (`Crop`) and it
    // can be in a Mercator projection (`Projection`).
    //
    // Note that, unless playback is mapped to simulation time, the video must be started
    // manually via the user interface.
    struct [[codegen::Dictionary(VideoTileProvider)]] Parameters {
        // The area of the globe that is covered by the video, given as the west, south,
        // east, and north edges in degrees. If a `Crop` is specified, these are the edges
        // of the cropped part. For an area that crosses the antimeridian, use an east
        // value that is larger than 180. If this value is not specified, the video covers
        // the entire globe.
        std::optional<glm::dvec4> extent [[codegen::Info(ExtentInfo)]];

        // The part of the video that contains the map, given as the left, top, right, and
        // bottom edges in pixels, measured from the top left corner of the video. The
        // edges can lie between two pixels. If this value is not specified, the entire
        // video is used. This value can only be used together with the `Extent`.
        std::optional<glm::dvec4> crop [[codegen::Info(CropInfo)]];

        enum class [[codegen::map(Projection)]] Projection {
            Equirectangular,
            Mercator
        };
        // The map projection that is used in the video. For a Mercator projection, the
        // `Extent` has to be between 85.06 degrees south and north. If this value is not
        // specified, the video has to be in an equirectangular projection. This value can
        // only be used together with the `Extent`.
        std::optional<Projection> projection [[codegen::Info(ProjectionInfo)]];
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
    , _crop(CropInfo)
    , _projection(ProjectionInfo)
    , _videoPlayer(dictionary)
{
    ZoneScoped;

    const Parameters p = codegen::bake<Parameters>(dictionary);

    _projection.addOptions({
        { std::to_underlying(Projection::Equirectangular), "Equirectangular" },
        { std::to_underlying(Projection::Mercator), "Mercator" }
    });

    if (p.extent.has_value()) {
        _extent = *p.extent;
        _crop = p.crop.value_or(_crop);
        if (p.projection.has_value()) {
            _projection = std::to_underlying(codegen::map<Projection>(*p.projection));
        }

        if (!updateMap()) {
            throw RuntimeError(std::format(
                "Invalid map for video tile layer: Extent ({}, {}, {}, {}), Crop ({}, "
                "{}, {}, {}). The extent must be west, south, east, and north in "
                "degrees, with west < east and south < north, and within {} degrees of "
                "the equator for a Mercator projection. The crop must be left, top, "
                "right, and bottom in pixels, with left < right and top < bottom",
                _extent.value().x, _extent.value().y, _extent.value().z,
                _extent.value().w, _crop.value().x, _crop.value().y, _crop.value().z,
                _crop.value().w, MaxMercatorLatitude
            ));
        }

        auto onMapChange = [this]() {
            if (!updateMap()) {
                // Invalid values are expected while the edges are changed one at a time
                LWARNING(
                    "Ignoring invalid map; west < east, south < north, left < right, and "
                    "top < bottom required, and no poles in a Mercator projection"
                );
            }
        };
        _extent.onChange(onMapChange);
        addProperty(_extent);
        _crop.onChange(onMapChange);
        addProperty(_crop);
        _projection.onChange(onMapChange);
        addProperty(_projection);

        _videoPlayer.setTransparentBorder(true);
    }
    else if (p.crop.has_value() || p.projection.has_value()) {
        throw RuntimeError(
            "Video tile layer specified a crop or a projection without an extent"
        );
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
        foundTile->second.texture != texture();

    if (foundTile == _tileCache.end() || textureChanged) {
        _tileCache[hash] = Tile {
            texture(),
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

    if (_videoPlayer.isInitialized() && needsProjection()) {
        renderMap();
    }
}

bool VideoTileProvider::updateMap() {
    const bool isMercator =
        _projection.value() == std::to_underlying(Projection::Mercator);
    if (isMercator && (_extent.value().y < -MaxMercatorLatitude ||
        _extent.value().w > MaxMercatorLatitude))
    {
        return false;
    }

    const bool hasCrop = _crop.value() != glm::dvec4(0.0);
    if (hasCrop && !isValidCrop(_crop)) {
        return false;
    }

    const std::optional<GeodeticPatch> patch = patchFromExtent(_extent);
    if (!patch.has_value()) {
        return false;
    }

    _extentPatch = patch;
    _cropArea = hasCrop ? std::optional<glm::dvec4>(_crop) : std::nullopt;
    _isMercator = isMercator;
    return true;
}

bool VideoTileProvider::needsProjection() const {
    return _cropArea.has_value() || _isMercator;
}

opengl::Texture* VideoTileProvider::texture() const {
    return needsProjection() && _mapTexture ?
        _mapTexture.get() :
        _videoPlayer.frameTexture().get();
}

void VideoTileProvider::createMapTexture(const glm::ivec2& size) {
    _mapTexture = std::make_unique<opengl::Texture>(
        opengl::Texture::FormatInit {
            .dimensions = glm::uvec3(size, 1),
            .type = GL_TEXTURE_2D,
            .format = opengl::Texture::Format::RGBA,
            .dataType = GL_UNSIGNED_BYTE
        },
        opengl::Texture::SamplerInit {
            .wrapping = opengl::Texture::WrappingMode::ClampToBorder,
            .borderColor = glm::vec4(0.f)
        }
    );
    glNamedFramebufferTexture(_mapFbo, GL_COLOR_ATTACHMENT0, *_mapTexture, 0);
}

void VideoTileProvider::renderMap() {
    ZoneScoped;
    TracyGpuZone("renderMap");

    if (!_program) {
        _program = opengl::ProgramObject::Build(
            "VideoProjection",
            absPath("${MODULE_VIDEO}/shaders/videoprojection_vs.glsl"),
            absPath("${MODULE_VIDEO}/shaders/videoprojection_fs.glsl")
        );
        opengl::updateUniformLocations(*_program, _uniformCache);
        glCreateFramebuffers(1, &_mapFbo);
        glCreateVertexArrays(1, &_emptyVao);
    }
    if (_program->isDirty()) [[unlikely]] {
        _program->rebuildFromFile();
        opengl::updateUniformLocations(*_program, _uniformCache);
    }

    const opengl::Texture& video = *_videoPlayer.frameTexture();
    const glm::dvec2 videoSize = glm::dvec2(video.dimensions());
    const glm::dvec4 crop =
        _cropArea.value_or(glm::dvec4(0.0, 0.0, videoSize.x, videoSize.y));
    const glm::dvec2 cropSize = glm::dvec2(crop.z - crop.x, crop.w - crop.y);

    // A Mercator map shows the latitudes farthest from the equator with the most detail.
    // The rows have to be as close together as they are there, to not lose any of it
    double nRows = cropSize.y;
    if (_isMercator) {
        const double size = _extentPatch->size().lat;
        const double step = size / (100.0 * cropSize.y);
        const bool isNorth =
            std::abs(_extentPatch->maxLat()) > std::abs(_extentPatch->minLat());
        const double lat =
            isNorth ? _extentPatch->maxLat() - step : _extentPatch->minLat() + step;
        const double position = mercatorTextureCoordinate(*_extentPatch, lat);
        nRows *= (isNorth ? 1.0 - position : position) * size / step;
    }

    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    const glm::ivec2 mapSize = glm::ivec2(glm::clamp(
        glm::ceil(glm::dvec2(cropSize.x, nRows)),
        glm::dvec2(1.0),
        glm::dvec2(maxSize)
    ));
    if (!_mapTexture || glm::ivec2(_mapTexture->dimensions()) != mapSize) {
        createMapTexture(mapSize);
    }

    const GLint previousFbo = opengl::FramebufferObject::getActiveObject();
    GLint previousProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glBindFramebuffer(GL_FRAMEBUFFER, _mapFbo);
    glViewport(0, 0, mapSize.x, mapSize.y);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    _program->activate();
    opengl::TextureUnit unit;
    unit.bind(video);
    _program->setUniform(_uniformCache.videoTexture, unit);
    // The crop is measured from the top, but the texture coordinates from the bottom
    _program->setUniform(
        _uniformCache.cropOffset,
        glm::vec2(crop.x / videoSize.x, 1.0 - crop.w / videoSize.y)
    );
    _program->setUniform(_uniformCache.cropScale, glm::vec2(cropSize / videoSize));
    _program->setUniform(_uniformCache.isMercator, _isMercator);
    _program->setUniform(
        _uniformCache.south,
        static_cast<float>(_extentPatch->minLat())
    );
    _program->setUniform(
        _uniformCache.latitudeSize,
        static_cast<float>(_extentPatch->size().lat)
    );
    glBindVertexArray(_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    _program->deactivate();

    glUseProgram(previousProgram);
    glBindFramebuffer(GL_FRAMEBUFFER, previousFbo);
    global::renderEngine->openglStateCache().resetBlendState();
    global::renderEngine->openglStateCache().resetDepthState();
    global::renderEngine->openglStateCache().resetPolygonAndClippingState();
    global::renderEngine->openglStateCache().resetViewportState();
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

    _mapTexture = nullptr;
    _program = nullptr;
    glDeleteFramebuffers(1, &_mapFbo);
    _mapFbo = 0;
    glDeleteVertexArrays(1, &_emptyVao);
    _emptyVao = 0;
}

} // namespace openspace
