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

#version 460 core

in Data {
  vec2 texCoords;
} in_data;

layout (location = 0) out vec4 out_color;

uniform sampler2D videoTexture;
// The part of the video that contains the map, in texture coordinates
uniform vec2 cropOffset;
uniform vec2 cropScale;
uniform bool isMercator;
// The southern edge and the height of the map in radians
uniform float south;
uniform float latitudeSize;


// Has to be the same calculation as `mercatorTextureCoordinate` in geodeticpatch.cpp
float mercatorDistance(float delta) {
  return 2.0 * atanh(sin(delta / 2.0) / cos(south + delta / 2.0));
}

void main() {
  vec2 uv = in_data.texCoords;
  if (isMercator) {
    uv.y = mercatorDistance(uv.y * latitudeSize) / mercatorDistance(latitudeSize);
  }
  out_color = texture(videoTexture, cropOffset + uv * cropScale);
}
