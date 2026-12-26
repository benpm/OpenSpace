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

#ifndef __OPENSPACE_MODULE_VIDEO___VIDEOTILEPROVIDER___H__
#define __OPENSPACE_MODULE_VIDEO___VIDEOTILEPROVIDER___H__

#include <modules/globebrowsing/src/tileprovider/tileprovider.h>

#include <modules/globebrowsing/src/basictypes.h>
#include <modules/globebrowsing/src/geodeticpatch.h>
#include <modules/globebrowsing/src/tileindex.h>
#include <modules/video/include/videoplayer.h>
#include <openspace/opengl/gl.h>
#include <openspace/opengl/uniformcache.h>
#include <openspace/properties/misc/optionproperty.h>
#include <openspace/properties/vector/dvec4property.h>
#include <map>
#include <memory>
#include <optional>

namespace openspace {

namespace opengl {
    class ProgramObject;
    class Texture;
} // namespace opengl

struct ChunkTile;

class VideoTileProvider : public TileProvider {
public:
    explicit VideoTileProvider(const Dictionary& dictionary);

    void update() override final;
    void reset() override final;
    int minLevel() override final;
    int maxLevel() override final;
    float noDataValueAsFloat() override final;
    ChunkTile chunkTile(TileIndex tileIndex, int parents, int maxParents = 1337) override;
    Tile tile(const TileIndex& tileIndex) override final;
    Tile::Status tileStatus(const TileIndex& tileIndex) override final;
    TileDepthTransform depthTransform() override final;

    static openspace::Documentation Documentation();

private:
    void internalInitialize() override final;
    void internalDeinitialize() override final;

    /**
     * Applies the current values of the extent, crop, and projection properties if they
     * describe a valid map. Otherwise, the last valid values stay in use.
     *
     * \return `true` if the values are valid
     */
    bool updateMap();

    /**
     * Returns `true` if the tiles cannot use the video directly.
     */
    bool needsProjection() const;

    /**
     * Renders the cropped map in the current video frame into the #_mapTexture, which is
     * always in an equirectangular projection.
     */
    void renderMap();
    void createMapTexture(const glm::ivec2& size);

    /**
     * Returns the texture that is shown on the globe.
     */
    opengl::Texture* texture() const;

    // Tile handling
    // Cache for rendering 1 frame
    std::map<TileIndex::TileHashKey, Tile> _tileCache;
    bool _tileIsReady = false;

    /// The west, south, east, and north edges of the video in degrees
    DVec4Property _extent;
    /// The left, top, right, and bottom edges of the map in the video in pixels
    DVec4Property _crop;
    OptionProperty _projection;
    /// The last valid value of `_extent`. If this is not set, the video covers the globe
    std::optional<GeodeticPatch> _extentPatch;
    /// The last valid value of `_crop`. If this is not set, the entire video is used
    std::optional<glm::dvec4> _cropArea;
    bool _isMercator = false;

    // Used only if the video has to be cropped or reprojected
    std::unique_ptr<opengl::ProgramObject> _program;
    UniformCache(videoTexture, cropOffset, cropScale, isMercator, south,
        latitudeSize) _uniformCache;
    std::unique_ptr<opengl::Texture> _mapTexture;
    GLuint _mapFbo = 0;
    GLuint _emptyVao = 0;

    VideoPlayer _videoPlayer;
};

} // namespace openspace

#endif // __OPENSPACE_MODULE_VIDEO___VIDEOTILEPROVIDER___H__
