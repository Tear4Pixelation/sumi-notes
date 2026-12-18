// Unit tests for the document scanning math: ulib/homography.cpp, ulib/imagewarp.cpp,
//  ulib/imageenhance.cpp and ulib/quaddetect.cpp.
// Unlike the rest of scribbletest, these need no GL context and no document, so they can also be built and
//  run on their own - which is how they get run in CI, where no display is available:
//
//   g++ -std=c++14 -O2 -DNDEBUG -I . -DSCANTEST_MAIN scribbletest/scantest.cpp ulib/geom.cpp
//       ulib/homography.cpp ulib/imagewarp.cpp ulib/imageenhance.cpp ulib/quaddetect.cpp
//       -o scantest -lpthread && ./scantest
//   (one command, run from the repo root.  NDEBUG is needed because geom.cpp's ASSERT would otherwise
//   pull in platform_assert, which lives in the application.)
//
// runScanTests() returns the number of failed checks and is also called from ScribbleTest::runAll().

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <chrono>

// stb is compiled into the app already (application.cpp, ulib/image.cpp); the standalone build brings its own
#ifdef SCANTEST_MAIN
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#endif
#include "stb/stb_image.h"
#include "stb/stb_image_write.h"

#include "ulib/imageenhance.h"
#include "ulib/imagewarp.h"
#include "ulib/quaddetect.h"
#include "ulib/threadutil.h"
#include <string>

static int nChecksFailed = 0;

static void checkTrue(bool condition, const char* what)
{
  if(!condition) {
    ++nChecksFailed;
    printf("FAIL: %s\n", what);
  }
}

static void checkNear(real actual, real expected, real eps, const char* what)
{
  if(!(std::abs(actual - expected) <= eps)) {
    ++nChecksFailed;
    printf("FAIL: %s (got %g, expected %g)\n", what, double(actual), double(expected));
  }
}

static void checkPointNear(Point actual, Point expected, real eps, const char* what)
{
  if(!(std::abs(actual.x - expected.x) <= eps && std::abs(actual.y - expected.y) <= eps)) {
    ++nChecksFailed;
    printf("FAIL: %s (got %g,%g, expected %g,%g)\n", what,
        double(actual.x), double(actual.y), double(expected.x), double(expected.y));
  }
}

// a quad with real perspective in it - opposite edges are not parallel
static const Point PERSPECTIVE_QUAD[4] = { Point(120, 80), Point(540, 140), Point(600, 720), Point(60, 640) };

static void testHomography()
{
  // unitToQuad must land the unit square's corners exactly on the quad's corners
  Transform3D unitToQuad = Transform3D::unitToQuad(PERSPECTIVE_QUAD);
  const Point unitCorners[4] = { Point(0,0), Point(1,0), Point(1,1), Point(0,1) };
  for(int ii = 0; ii < 4; ++ii)
    checkPointNear(unitToQuad.map(unitCorners[ii]), PERSPECTIVE_QUAD[ii], 1e-9, "unitToQuad corner");
  checkTrue(!unitToQuad.isAffine(), "perspective quad should not give an affine transform");

  // inverse round trip
  Transform3D quadToUnit = unitToQuad.inverse();
  for(int ii = 0; ii < 4; ++ii)
    checkPointNear(quadToUnit.map(PERSPECTIVE_QUAD[ii]), unitCorners[ii], 1e-9, "quadToUnit corner");
  checkTrue(approxEq(unitToQuad*quadToUnit, Transform3D(), 1e-9), "T * T^-1 should be identity");

  // a parallelogram is an affine mapping, and must agree with the equivalent Transform2D
  const Point parallelogram[4] = { Point(10, 20), Point(110, 40), Point(130, 140), Point(30, 120) };
  Transform3D affine = Transform3D::unitToQuad(parallelogram);
  checkTrue(affine.isAffine(), "parallelogram should give an affine transform");
  Transform2D equivalent(100, 20, 20, 100, 10, 20);  // columns (1,0)->(100,20), (0,1)->(20,100), origin (10,20)
  checkTrue(approxEq(affine, Transform3D(equivalent), 1e-9), "affine quad should match Transform2D");

  // quadToQuad of a quad onto itself is the identity
  checkTrue(approxEq(Transform3D::quadToQuad(PERSPECTIVE_QUAD, PERSPECTIVE_QUAD), Transform3D(), 1e-9),
      "quadToQuad onto itself should be identity");

  // quadToQuad must map each source corner onto the matching destination corner
  const Point destQuad[4] = { Point(0,0), Point(400,0), Point(400,560), Point(0,560) };
  Transform3D srcToDest = Transform3D::quadToQuad(PERSPECTIVE_QUAD, destQuad);
  for(int ii = 0; ii < 4; ++ii)
    checkPointNear(srcToDest.map(PERSPECTIVE_QUAD[ii]), destQuad[ii], 1e-6, "quadToQuad corner");

  // straight lines must stay straight: the image of a midpoint of an edge is on the image of that edge
  Point srcEdgeMid = (PERSPECTIVE_QUAD[0] + PERSPECTIVE_QUAD[1])*real(0.5);
  Point mappedMid = srcToDest.map(srcEdgeMid);
  checkNear(mappedMid.y, 0, 1e-6, "top edge should map onto the top edge");

  // degenerate input must be reported, not silently produce garbage
  const Point collinear[4] = { Point(0,0), Point(10,10), Point(20,20), Point(30,30) };
  checkTrue(!Transform3D::unitToQuad(collinear).isValid(), "collinear quad should be invalid");
  checkTrue(!isConvexQuad(collinear), "collinear quad should not be convex");
  const Point bowtie[4] = { Point(0,0), Point(100,0), Point(0,100), Point(100,100) };
  checkTrue(!isConvexQuad(bowtie), "self-intersecting quad should not be convex");
  checkTrue(isConvexQuad(PERSPECTIVE_QUAD), "perspective quad should be convex");
}

static std::vector<unsigned int> makeGradient(int width, int height)
{
  std::vector<unsigned int> pixels(size_t(width)*height);
  unsigned char* bytes = (unsigned char*)pixels.data();
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      unsigned char* pixel = bytes + (size_t(y)*width + x)*4;
      pixel[0] = (unsigned char)(x*255/(width - 1));
      pixel[1] = (unsigned char)(y*255/(height - 1));
      pixel[2] = (unsigned char)((x + y) & 0xFF);
      pixel[3] = 255;
    }
  }
  return pixels;
}

static const unsigned char* pixelAt(const std::vector<unsigned int>& pixels, int width, int x, int y)
{
  return (const unsigned char*)pixels.data() + (size_t(y)*width + x)*4;
}

static void testWarp()
{
  const int srcw = 64, srch = 48;
  std::vector<unsigned int> source = makeGradient(srcw, srch);

  // 1. warping the whole image onto an identical-size destination must reproduce it exactly
  {
    const Point wholeImage[4] =
        { Point(0,0), Point(srcw,0), Point(srcw,srch), Point(0,srch) };
    std::vector<unsigned int> dest(size_t(srcw)*srch, 0u);
    warpQuadRGBA(source.data(), srcw, srch, dest.data(), srcw, srch, wholeImage);
    int nDiff = 0;
    for(size_t ii = 0; ii < source.size(); ++ii)
      nDiff += (source[ii] != dest[ii]) ? 1 : 0;
    checkTrue(nDiff == 0, "identity warp should reproduce the source exactly");
  }

  // 2. a solid-color source must come out solid, whatever the perspective - this is what catches
  //    premultiply and sample-weighting mistakes, which show up as darkening or fringing
  {
    std::vector<unsigned int> solid(size_t(srcw)*srch);
    unsigned char* solidBytes = (unsigned char*)solid.data();
    for(int ii = 0; ii < srcw*srch; ++ii) {
      solidBytes[ii*4 + 0] = 200;  solidBytes[ii*4 + 1] = 100;
      solidBytes[ii*4 + 2] = 50;   solidBytes[ii*4 + 3] = 255;
    }
    // stay well inside the source so that no destination pixel samples off the edge
    const Point insetQuad[4] = { Point(8,6), Point(52,10), Point(56,40), Point(6,38) };
    const int dstw = 40, dsth = 30;
    std::vector<unsigned int> dest(size_t(dstw)*dsth, 0u);
    warpQuadRGBA(solid.data(), srcw, srch, dest.data(), dstw, dsth, insetQuad);
    int nBad = 0;
    for(int y = 0; y < dsth; ++y) {
      for(int x = 0; x < dstw; ++x) {
        const unsigned char* pixel = pixelAt(dest, dstw, x, y);
        if(pixel[0] != 200 || pixel[1] != 100 || pixel[2] != 50 || pixel[3] != 255)
          ++nBad;
      }
    }
    checkTrue(nBad == 0, "perspective warp of a solid color should stay solid");
  }

  // 3. an axis-aligned quad is a plain crop, so the result must match the source pixels one for one
  {
    const Point cropQuad[4] = { Point(10,8), Point(42,8), Point(42,32), Point(10,32) };
    const int dstw = 32, dsth = 24;
    std::vector<unsigned int> dest(size_t(dstw)*dsth, 0u);
    warpQuadRGBA(source.data(), srcw, srch, dest.data(), dstw, dsth, cropQuad);
    int nDiff = 0;
    for(int y = 0; y < dsth; ++y) {
      for(int x = 0; x < dstw; ++x) {
        const unsigned char* got = pixelAt(dest, dstw, x, y);
        const unsigned char* want = pixelAt(source, srcw, x + 10, y + 8);
        for(int channel = 0; channel < 4; ++channel)
          nDiff += (got[channel] != want[channel]) ? 1 : 0;
      }
    }
    checkTrue(nDiff == 0, "axis-aligned unit-scale warp should be an exact crop");
  }

  // 4. round trip: flatten a perspective quad, then push the result back through the inverse mapping and
  //    check it lands back on the original pixels
  {
    const Point quad[4] = { Point(12,9), Point(50,14), Point(54,38), Point(9,35) };
    int dstw = 0, dsth = 0;
    quadOutputSize(quad, 0, &dstw, &dsth);
    checkTrue(dstw > 0 && dsth > 0, "quadOutputSize should give a usable size");
    std::vector<unsigned int> flattened(size_t(dstw)*dsth, 0u);
    warpQuadRGBA(source.data(), srcw, srch, flattened.data(), dstw, dsth, quad, NULL);

    // map back: destination is the full source, source is the flattened image
    const Point flatQuad[4] = { Point(0,0), Point(dstw,0), Point(dstw,dsth), Point(0,dsth) };
    std::vector<unsigned int> restored(size_t(srcw)*srch, 0u);
    warpPerspectiveRGBA(flattened.data(), dstw, dsth, restored.data(), srcw, srch,
        Transform3D::quadToQuad(quad, flatQuad), 1, NULL);

    // only compare well inside the quad; resampling twice blurs the boundary, and the gradient is smooth
    //  so a couple of levels of error is expected
    real worstError = 0;
    for(int y = 14; y < 32; ++y) {
      for(int x = 18; x < 46; ++x) {
        const unsigned char* got = pixelAt(restored, srcw, x, y);
        const unsigned char* want = pixelAt(source, srcw, x, y);
        for(int channel = 0; channel < 3; ++channel)
          worstError = std::max(worstError, real(std::abs(int(got[channel]) - int(want[channel]))));
      }
    }
    checkTrue(worstError <= 6, "round trip through the warp should recover the original");
    if(worstError > 6)
      printf("   worst round trip error was %g\n", double(worstError));
  }

  // 5. destination pixels that sample off the edge of the source must come out transparent, not black
  {
    const Point overhangQuad[4] =
        { Point(-20,-20), Point(srcw + 20,-20), Point(srcw + 20, srch + 20), Point(-20, srch + 20) };
    const int dstw = 40, dsth = 30;
    std::vector<unsigned int> dest(size_t(dstw)*dsth, 0xFFFFFFFFu);
    warpQuadRGBA(source.data(), srcw, srch, dest.data(), dstw, dsth, overhangQuad);
    checkTrue(pixelAt(dest, dstw, 0, 0)[3] == 0, "corner outside the source should be transparent");
    checkTrue(pixelAt(dest, dstw, dstw/2, dsth/2)[3] == 255, "center should still be opaque");
  }
}

static void testOutputSize()
{
  // a 2:1 quad should give a 2:1 output, capped at maxdim
  const Point quad[4] = { Point(0,0), Point(400,0), Point(400,200), Point(0,200) };
  int width = 0, height = 0;
  quadOutputSize(quad, 100, &width, &height);
  checkTrue(width == 100 && height == 50, "quadOutputSize should cap the long edge and keep the ratio");
  // maxdim larger than the quad must not upscale
  quadOutputSize(quad, 4000, &width, &height);
  checkTrue(width == 400 && height == 200, "quadOutputSize should never upscale");
  // degenerate quad
  const Point degenerate[4] = { Point(5,5), Point(5,5), Point(5,5), Point(5,5) };
  quadOutputSize(degenerate, 100, &width, &height);
  checkTrue(width == 0 && height == 0, "degenerate quad should give an empty size");
}

// a page lit unevenly from the left: brightness ramps across the image, which is what flattenIllumination
//  is supposed to remove.  Optionally stamps dark squares on it to stand in for text.
static std::vector<unsigned int> makeShadedPage(int width, int height, bool withText)
{
  std::vector<unsigned int> pixels(size_t(width)*height);
  unsigned char* bytes = (unsigned char*)pixels.data();
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      // 40% brightness on the left rising to 100% on the right
      float shading = 0.4f + 0.6f*x/(width - 1);
      unsigned char value = (unsigned char)(220*shading);
      unsigned char* pixel = bytes + (size_t(y)*width + x)*4;
      pixel[0] = value;  pixel[1] = value;  pixel[2] = value;  pixel[3] = 255;
    }
  }
  if(withText) {
    // a row of dark blocks across the middle, so they meet the same range of background brightness
    for(int blockX = 20; blockX + 8 < width; blockX += 40) {
      for(int y = height/2; y < height/2 + 8; ++y) {
        for(int x = blockX; x < blockX + 8; ++x) {
          unsigned char* pixel = bytes + (size_t(y)*width + x)*4;
          pixel[0] = pixel[0]/4;  pixel[1] = pixel[1]/4;  pixel[2] = pixel[2]/4;
        }
      }
    }
  }
  return pixels;
}

static unsigned char* pixelBytes(std::vector<unsigned int>& pixels, int width, int x, int y)
{
  return (unsigned char*)&pixels[size_t(y)*width + x];
}

// multiply a rectangle by a color (0-255 per channel = 0-1), as ink, highlighter or a shadow would
static void multiplyRect(std::vector<unsigned int>& pixels, int width, int left, int top, int right, int bottom,
    float red, float green, float blue)
{
  for(int y = top; y < bottom; ++y) {
    for(int x = left; x < right; ++x) {
      unsigned char* pixel = pixelBytes(pixels, width, x, y);
      pixel[0] = (unsigned char)(pixel[0]*red/255);
      pixel[1] = (unsigned char)(pixel[1]*green/255);
      pixel[2] = (unsigned char)(pixel[2]*blue/255);
    }
  }
}

static std::vector<unsigned int> makePlainPage(int width, int height, unsigned char red, unsigned char green,
    unsigned char blue)
{
  std::vector<unsigned int> pixels(size_t(width)*height);
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      unsigned char* pixel = pixelBytes(pixels, width, x, y);
      pixel[0] = red;  pixel[1] = green;  pixel[2] = blue;  pixel[3] = 255;
    }
  }
  return pixels;
}

static void testFlattenIllumination()
{
  const int width = 240, height = 180;

  // 1. a pure shading ramp is entirely illumination, so all of it should divide out to white.  Only the
  //    interior is checked: at the edges the closing's window is clipped, which biases it slightly
  {
    std::vector<unsigned int> page = makeShadedPage(width, height, false);
    flattenIllumination(page.data(), width, height, true);
    int worstError = 0;
    for(int y = 0; y < height; ++y) {
      for(int x = 12; x < width - 12; ++x)
        worstError = std::max(worstError, std::abs(pixelBytes(page, width, x, y)[0] - 255));
    }
    checkTrue(worstError <= 3, "flattening a pure shading ramp should give white");
    if(worstError > 3)
      printf("   worst deviation from white was %d\n", worstError);
  }

  // 2. with text on the page, the background must still flatten to white while the text stays dark -
  //    including the text on the dim left side, which is the whole point of doing this locally
  {
    std::vector<unsigned int> page = makeShadedPage(width, height, true);
    // before: the darkest background on the right is brighter than the text on the left, so no single
    //  global threshold could separate them.  This is the condition the filter has to fix.
    int leftText = pixelBytes(page, width, 22, height/2)[0];
    int rightBackground = pixelBytes(page, width, width - 30, 10)[0];
    checkTrue(leftText < rightBackground, "test image should have overlapping text and background levels");

    flattenIllumination(page.data(), width, height, true);
    int worstBackground = 0;
    for(int x = 0; x < width; ++x)
      worstBackground = std::max(worstBackground, std::abs(pixelBytes(page, width, x, 5)[0] - 255));
    checkTrue(worstBackground <= 20, "background should flatten to near white with text present");
    int brightestText = 0;
    for(int blockX = 20; blockX + 8 < width; blockX += 40) {
      for(int x = blockX + 2; x < blockX + 6; ++x)
        brightestText = std::max(brightestText, int(pixelBytes(page, width, x, height/2 + 4)[0]));
    }
    checkTrue(brightestText < 100, "text should stay dark after flattening");
    if(brightestText >= 100)
      printf("   brightest text pixel was %d\n", brightestText);
  }

  // 3. a hard shadow edge (a hand or the phone, close to the page): the paper must come out white right
  //    up to the edge on both sides.  A blur wide enough to ignore text smears the edge into a grey and a
  //    bright band each as wide as its radius - the old filter left a band ~1/12 of the page wide.
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 236, 234, 228);
    multiplyRect(page, width, width/2, 0, width, height, 128, 128, 128);
    for(int blockX = 20; blockX + 8 < width; blockX += 24)
      multiplyRect(page, width, blockX, 40, blockX + 6, 48, 40, 40, 40);
    flattenIllumination(page.data(), width, height, false);
    int darkestPaper = 255;
    for(int y = 60; y < height; ++y) {
      for(int x = 0; x < width; ++x) {
        if(std::abs(x - width/2) > 8)
          darkestPaper = std::min(darkestPaper, int(pixelBytes(page, width, x, y)[1]));
      }
    }
    checkTrue(darkestPaper >= 225, "paper beside a hard shadow edge should flatten to white");
    if(darkestPaper < 225)
      printf("   darkest paper pixel beside the shadow edge was %d\n", darkestPaper);
    // and the text in the shadow is as dark as the text in the light
    int litText = pixelBytes(page, width, 22, 44)[1], shadowText = pixelBytes(page, width, 20 + 24*6 + 2, 44)[1];
    checkTrue(std::abs(litText - shadowText) <= 12, "text in a shadow should match text in the light");
  }

  // 4. a highlighter stroke is wider than any pen line: blurring counted it as background and bleached it,
  //    the closing on the brightest channel does not see it at all
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 240, 238, 232);
    multiplyRect(page, width, 20, 70, 220, 100, 255, 240, 80);  // yellow, 30 px tall
    flattenIllumination(page.data(), width, height, false);
    const unsigned char* highlight = pixelBytes(page, width, 120, 85);
    checkTrue(highlight[2] < 120 && highlight[0] > 230, "a highlighter stroke should stay yellow");
    if(!(highlight[2] < 120 && highlight[0] > 230))
      printf("   highlighter came out %d,%d,%d\n", highlight[0], highlight[1], highlight[2]);
  }

  // 5. a warm lamp: the paper should come out neutral, and the cast must not be taken from the ink
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 250, 220, 170);
    multiplyRect(page, width, 30, 30, 200, 60, 40, 60, 180);  // a block of blue ink
    flattenIllumination(page.data(), width, height, false);
    const unsigned char* paper = pixelBytes(page, width, 120, 120);
    checkTrue(std::abs(paper[0] - paper[2]) <= 6 && paper[1] >= 245, "a lamp's color cast should be removed");
    const unsigned char* ink = pixelBytes(page, width, 120, 45);
    checkTrue(ink[2] > ink[0] + 60, "blue ink should stay blue after removing the cast");
  }

  // 6. a photo printed on the page is much darker than paper, and much larger than the closing: it must be
  //    filled in from the paper around it, not taken as a deep shadow and brightened to paper white
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 240, 240, 240);
    multiplyRect(page, width, 60, 50, 180, 130, 60, 70, 80);
    flattenIllumination(page.data(), width, height, false);
    checkTrue(pixelBytes(page, width, 120, 90)[0] < 100, "a dark printed area should stay dark");
  }

  // 6b. a picked paper color (the scan dialog's pipette).  Without it, a page mostly covered by colored
  //    paper takes that color for the paper's (the median of bright cells) and bleaches it white, and a light
  //    picture passes the darkness test and is bleached too.  With it, both keep their color.
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 240, 236, 220);
    multiplyRect(page, width, 0, 50, width, height, 255, 205, 215);  // pink paper, over 70% of the page
    PaperColor picked = samplePaperColor(page.data(), width, height, width/2, 20, 6);
    checkTrue(picked.picked && std::abs(picked.rgb[1] - 236) < 2, "samplePaperColor should read the paper");
    std::vector<unsigned int> automatic = page;
    flattenIllumination(automatic.data(), width, height, false);
    flattenIllumination(page.data(), width, height, false, picked);
    const unsigned char* pink = pixelBytes(page, width, 120, 120);
    const unsigned char* paper = pixelBytes(page, width, 120, 20);
    checkTrue(pink[0] > pink[1] + 30, "with a picked paper color, colored paper should keep its color");
    checkTrue(paper[0] >= 245 && paper[2] >= 245, "with a picked paper color, the paper itself should be white");
    // the case the pick exists for: if this starts passing without it, the pipette is no longer needed
    const unsigned char* bleached = pixelBytes(automatic, width, 120, 120);
    checkTrue(bleached[0] - bleached[1] < 10, "(baseline) without a pick, majority colored paper is bleached");
  }
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 240, 238, 232);
    multiplyRect(page, width, 40, 40, 200, 150, 120, 190, 130);  // a light green picture, ~40% of the page
    for(int blockX = 10; blockX + 6 < width; blockX += 20)
      multiplyRect(page, width, blockX, 15, blockX + 4, 25, 40, 40, 160);  // blue ink above it
    PaperColor picked = samplePaperColor(page.data(), width, height, 10, 170, 6);
    flattenIllumination(page.data(), width, height, false, picked);
    const unsigned char* picture = pixelBytes(page, width, 120, 95);
    checkTrue(picture[0] < 150 && picture[1] > 170, "with a picked paper color, a light picture should keep its color");
    if(!(picture[0] < 150 && picture[1] > 170))
      printf("   picture came out %d,%d,%d\n", picture[0], picture[1], picture[2]);
    const unsigned char* ink = pixelBytes(page, width, 12, 20);
    checkTrue(ink[2] > ink[0] + 60 && ink[0] < 80, "a pick should not change how ink is flattened");
  }
  {
    // colored paper over most of a page, the only plain paper a strip at the top: the light inside the colored
    //  area is filled in from that strip, and must stay smooth however far from it.  A fill with a fixed reach
    //  dropped to a global value past it, and the color came out in patches with hard edges
    const int tallWidth = 240, tallHeight = 480;
    std::vector<unsigned int> page = makePlainPage(tallWidth, tallHeight, 236, 226, 208);
    multiplyRect(page, tallWidth, 0, 60, tallWidth, tallHeight, 255, 204, 215);
    // a lamp to the right: the light falls to 60% at the left edge, which the strip at the top shows
    for(int x = 0; x < tallWidth; ++x) {
      float light = 255*(0.6f + 0.4f*x/(tallWidth - 1));
      multiplyRect(page, tallWidth, x, 0, x + 1, tallHeight, light, light, light);
    }
    PaperColor picked = samplePaperColor(page.data(), tallWidth, tallHeight, tallWidth/2, 20, 6);
    flattenIllumination(page.data(), tallWidth, tallHeight, false, picked);
    int lowest = 255, highest = 0;
    for(int y = 80; y < tallHeight; y += 4) {
      for(int x = 0; x < tallWidth; x += 4) {
        int green = pixelBytes(page, tallWidth, x, y)[1];
        lowest = std::min(lowest, green);
        highest = std::max(highest, green);
      }
    }
    checkTrue(highest - lowest <= 10, "colored paper far from the plain paper should come out even, not in patches");
    if(highest - lowest > 10)
      printf("   colored paper's green ranged %d .. %d\n", lowest, highest);
  }
  {
    // a yellow note on pink paper: where the two meet, a cell of mixed pink and yellow can match the picked
    //  paper's tint, and was taken for plain paper - its pink tint then spread into the paper estimate around
    //  it, and the pink beside the note came out white
    std::vector<unsigned int> page = makePlainPage(width, height, 238, 228, 210);
    multiplyRect(page, width, 0, 40, width, height, 255, 215, 248);     // pink (240, 192, 204) below a strip of paper
    // the note (its own color, not a tint over the pink), with the soft edge a lens gives it
    const float note[3] = {246, 234, 150};
    for(int y = 80; y < 160; ++y) {
      for(int x = 112; x < width; ++x) {
        float cover = std::max(0.0f, std::min(1.0f, (x - 112)/12.0f));
        unsigned char* pixel = pixelBytes(page, width, x, y);
        for(int channel = 0; channel < 3; ++channel)
          pixel[channel] = (unsigned char)(pixel[channel]*(1 - cover) + note[channel]*cover);
      }
    }
    PaperColor picked = samplePaperColor(page.data(), width, height, width/2, 15, 6);
    flattenIllumination(page.data(), width, height, false, picked);
    int brightestPink = 0;
    for(int y = 90; y < 150; y += 2) {
      for(int x = 60; x < 108; x += 2)
        brightestPink = std::max(brightestPink, int(pixelBytes(page, width, x, y)[1]));
    }
    checkTrue(brightestPink < 230, "pink beside a yellow note should stay pink");
    if(brightestPink >= 230)
      printf("   pink beside the note came out with green up to %d\n", brightestPink);
  }

  // 7. alpha must be left alone
  {
    std::vector<unsigned int> page = makeShadedPage(width, height, true);
    unsigned char* bytes = (unsigned char*)page.data();
    bytes[3] = 0;  // make one pixel transparent
    flattenIllumination(page.data(), width, height, false);
    checkTrue(bytes[3] == 0, "flattening should not touch alpha");
    checkTrue(bytes[(size_t(5)*width + 100)*4 + 3] == 255, "opaque pixels should stay opaque");
  }
}

static void testWhitenAndSharpen()
{
  const int width = 200, height = 160;
  // paper noise goes to white, pencil is kept, ink keeps its hue
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 255, 255, 255);
    for(int y = 0; y < height; ++y) {
      for(int x = 0; x < width; ++x) {
        unsigned char* pixel = pixelBytes(page, width, x, y);
        int noise = int((x*7 + y*13) % 9);  // 0..8 levels below white
        pixel[0] = pixel[1] = pixel[2] = (unsigned char)(255 - noise);
      }
    }
    multiplyRect(page, width, 20, 20, 180, 24, 185, 185, 185);  // pencil: darkness ~70
    multiplyRect(page, width, 20, 60, 180, 66, 40, 60, 180);    // blue ink
    multiplyRect(page, width, 20, 100, 180, 106, 20, 20, 20);   // black ink
    whitenPaper(page.data(), width, height);
    int darkestPaper = 255;
    for(int x = 0; x < width; ++x)
      darkestPaper = std::min(darkestPaper, int(pixelBytes(page, width, x, 140)[0]));
    checkTrue(darkestPaper == 255, "whitenPaper should turn paper noise pure white");
    int pencil = pixelBytes(page, width, 100, 22)[0];
    checkTrue(pencil <= 195, "whitenPaper should keep a light pencil line");
    if(pencil > 195)
      printf("   pencil came out %d\n", pencil);
    const unsigned char* blue = pixelBytes(page, width, 100, 62);
    checkTrue(blue[2] > blue[0] + 80, "whitenPaper should keep the hue of colored ink");
  }
  // faded ink is darkened; a blank page with only noise is not stretched into ink
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 255, 255, 255);
    for(int row = 0; row < 8; ++row)
      multiplyRect(page, width, 20, 20 + row*16, 180, 26 + row*16, 150, 150, 150);  // darkness ~100
    whitenPaper(page.data(), width, height);
    checkTrue(pixelBytes(page, width, 100, 22)[0] < 110, "whitenPaper should darken faded ink");
    std::vector<unsigned int> blank = makePlainPage(width, height, 250, 250, 250);
    whitenPaper(blank.data(), width, height);
    checkTrue(pixelBytes(blank, width, 100, 80)[0] == 255, "a blank page should come out white");
  }
  // unsharp mask steepens an edge and leaves flat areas alone
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 220, 220, 220);
    multiplyRect(page, width, 100, 0, width, height, 100, 100, 100);
    sharpenLuma(page.data(), width, height, 0.6f);
    checkTrue(pixelBytes(page, width, 50, 80)[0] == 220, "sharpening should not change a flat area");
    checkTrue(pixelBytes(page, width, 99, 80)[0] > 220 && pixelBytes(page, width, 100, 80)[0] < 86,
        "sharpening should steepen an edge");
  }
  // greyscale must set all three channels to the luma, and leave alpha alone
  {
    std::vector<unsigned int> colored(4);
    unsigned char* colorBytes = (unsigned char*)colored.data();
    for(int ii = 0; ii < 4; ++ii) {
      colorBytes[ii*4 + 0] = 255;  colorBytes[ii*4 + 1] = 0;
      colorBytes[ii*4 + 2] = 0;    colorBytes[ii*4 + 3] = 128;
    }
    toGreyscale(colored.data(), 4, 1);
    checkTrue(colorBytes[0] == colorBytes[1] && colorBytes[1] == colorBytes[2],
        "greyscale should equalize the channels");
    checkTrue(colorBytes[0] > 60 && colorBytes[0] < 90, "pure red should give roughly 0.3 luma");
    checkTrue(colorBytes[3] == 128, "greyscale should not touch alpha");
  }
}

static void testBinarize()
{
  const int width = 240, height = 180;
  // a shaded page through the whole mono filter: only black and white, blocks black and paper white on
  //  both the dim and the bright side
  {
    std::vector<unsigned int> page = makeShadedPage(width, height, true);
    enhanceDocument(page.data(), width, height, SCAN_MONO);
    int nNotBinary = 0;
    for(int ii = 0; ii < width*height; ++ii) {
      int value = ((unsigned char*)page.data())[ii*4];
      nNotBinary += (value != 0 && value != 255) ? 1 : 0;
    }
    checkTrue(nNotBinary == 0, "mono should output only black or white");
    checkTrue(pixelBytes(page, width, 24, height/2 + 4)[0] == 0, "text on the dim side should be black");
    checkTrue(pixelBytes(page, width, 184, height/2 + 4)[0] == 0, "text on the bright side should be black");
    checkTrue(pixelBytes(page, width, 10, 5)[0] == 255, "blank paper on the dim side should be white");
    checkTrue(pixelBytes(page, width, 200, 5)[0] == 255, "blank paper on the bright side should be white");
  }
  // pencil and colored pens are ink, highlighter is not (the old mean-minus-offset threshold blackened
  //  pink highlighter, and the text on it disappeared into the black)
  {
    const int pageWidth = 600, pageHeight = 400;  // a highlighter stroke is ~1/30 of the page tall
    std::vector<unsigned int> page = makePlainPage(pageWidth, pageHeight, 255, 255, 255);
    multiplyRect(page, pageWidth, 40, 40, 560, 43, 175, 175, 180);    // pencil
    multiplyRect(page, pageWidth, 40, 80, 560, 84, 195, 35, 45);      // red pen
    multiplyRect(page, pageWidth, 40, 140, 560, 160, 255, 160, 205);  // pink highlighter
    multiplyRect(page, pageWidth, 40, 220, 560, 240, 255, 238, 80);   // yellow highlighter
    multiplyRect(page, pageWidth, 100, 148, 400, 151, 30, 30, 30);    // a pen line written over the pink
    binarizeDocument(page.data(), pageWidth, pageHeight);
    checkTrue(pixelBytes(page, pageWidth, 300, 41)[0] == 0, "pencil should be ink in mono");
    checkTrue(pixelBytes(page, pageWidth, 300, 82)[0] == 0, "red pen should be ink in mono");
    int highlighterInk = 0;
    for(int y = 140; y < 160; ++y) {
      for(int x = 40; x < 560; ++x) {
        if(y < 146 || y > 153 || x < 95 || x > 405)  // away from the pen line on it
          highlighterInk += pixelBytes(page, pageWidth, x, y)[0] == 0 ? 1 : 0;
      }
    }
    for(int y = 220; y < 240; ++y) {
      for(int x = 40; x < 560; ++x)
        highlighterInk += pixelBytes(page, pageWidth, x, y)[0] == 0 ? 1 : 0;
    }
    checkTrue(highlighterInk == 0, "highlighter should not be ink in mono");
    if(highlighterInk)
      printf("   %d highlighter pixels came out black\n", highlighterInk);
    checkTrue(pixelBytes(page, pageWidth, 250, 149)[0] == 0, "a pen line over highlighter should be ink");
  }
  // a soft-edged dark stroke is cut at its half-contrast edge, not fattened: 6 px wide in, 6 +-1 out
  {
    std::vector<unsigned int> page = makePlainPage(width, height, 255, 255, 255);
    for(int x = 0; x < width; ++x) {
      // a 6 px bar centred at 100.5 with a linear 4 px ramp each side, the way a lens blurs pen
      float distance = std::abs(x + 0.5f - 100.5f);
      float coverage = std::max(0.0f, std::min(1.0f, (5.0f - distance)/4));
      unsigned char value = (unsigned char)(255 - coverage*230);
      for(int y = 0; y < height; ++y) {
        unsigned char* pixel = pixelBytes(page, width, x, y);
        pixel[0] = pixel[1] = pixel[2] = value;
      }
    }
    binarizeDocument(page.data(), width, height);
    int strokeWidth = 0;
    for(int x = 0; x < width; ++x)
      strokeWidth += pixelBytes(page, width, x, 90)[0] == 0 ? 1 : 0;
    checkTrue(std::abs(strokeWidth - 6) <= 1, "mono should keep a stroke's width");
    if(std::abs(strokeWidth - 6) > 1)
      printf("   stroke came out %d px wide\n", strokeWidth);
  }
}

static void testRotate()
{
  const int width = 5, height = 3;
  std::vector<unsigned int> source(size_t(width)*height);
  for(int ii = 0; ii < width*height; ++ii)
    source[ii] = 0xFF000000u | ii;  // each pixel carries its own index

  // a quarter turn swaps the axes and moves the top left corner to the top right
  std::vector<unsigned int> turned(size_t(width)*height);
  rotateQuarterTurns(source.data(), width, height, turned.data(), 1);
  checkTrue(turned[height - 1] == source[0], "90 degrees should move the top left to the top right");

  // four quarter turns, one at a time, must come back to exactly the original
  std::vector<unsigned int> scratch(size_t(width)*height), current = source;
  int curw = width, curh = height;
  for(int turn = 0; turn < 4; ++turn) {
    rotateQuarterTurns(current.data(), curw, curh, scratch.data(), 1);
    current = scratch;
    std::swap(curw, curh);
  }
  checkTrue(curw == width && curh == height, "four quarter turns should restore the dimensions");
  checkTrue(current == source, "four quarter turns should restore the image");

  // 180 must equal two 90s, and -90 must equal three 90s
  std::vector<unsigned int> half(size_t(width)*height), viaTwo(size_t(width)*height);
  rotateQuarterTurns(source.data(), width, height, half.data(), 2);
  rotateQuarterTurns(source.data(), width, height, scratch.data(), 1);
  rotateQuarterTurns(scratch.data(), height, width, viaTwo.data(), 1);
  checkTrue(half == viaTwo, "one 180 should equal two 90s");
  std::vector<unsigned int> negative(size_t(width)*height), viaThree(size_t(width)*height);
  rotateQuarterTurns(source.data(), width, height, negative.data(), -1);
  rotateQuarterTurns(half.data(), width, height, viaThree.data(), 1);
  checkTrue(negative == viaThree, "-90 should equal 270");
}

static void testEnhanceDocument()
{
  const int width = 240, height = 180;
  // every filter must leave the buffer intact and, except for SCAN_ORIGINAL, actually change it
  const ScanFilter filters[4] = { SCAN_ORIGINAL, SCAN_COLOR, SCAN_GREYSCALE, SCAN_MONO };
  for(int ii = 0; ii < 4; ++ii) {
    std::vector<unsigned int> page = makeShadedPage(width, height, true);
    const std::vector<unsigned int> original = page;
    enhanceDocument(page.data(), width, height, filters[ii]);
    if(filters[ii] == SCAN_ORIGINAL)
      checkTrue(page == original, "SCAN_ORIGINAL should leave the image untouched");
    else {
      checkTrue(page != original, "filters should change the image");
      // the background should end up bright whichever filter was used
      const unsigned char* bytes = (const unsigned char*)page.data();
      checkTrue(bytes[(size_t(5)*width + 120)*4] > 200, "background should end up bright");
    }
  }
}

// render a bright page on a dark background, optionally with dark bars on it standing in for text
static std::vector<unsigned int> makePhotoOfPage(int width, int height, const Point quad[4], bool withText)
{
  std::vector<unsigned int> pixels(size_t(width)*height);
  unsigned char* bytes = (unsigned char*)pixels.data();
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      Point sample(x + 0.5, y + 0.5);
      // TL, TR, BR, BL winds clockwise on screen, and y grows downward, so an interior point is on the
      //  positive side of every edge
      bool inside = true;
      for(int corner = 0; corner < 4 && inside; ++corner) {
        Point edge = quad[(corner + 1) % 4] - quad[corner];
        inside = cross(edge, sample - quad[corner]) >= 0;
      }
      unsigned char value = inside ? 235 : 40;
      unsigned char* pixel = bytes + (size_t(y)*width + x)*4;
      pixel[0] = value;  pixel[1] = value;  pixel[2] = value;  pixel[3] = 255;
    }
  }
  if(withText) {
    // bars spanning the middle of the page: strong horizontal edges that are *inside* the page, so they
    //  will out-vote nothing but would fool a detector that picked the strongest lines instead of the
    //  outermost ones
    Point center(0, 0);
    for(int corner = 0; corner < 4; ++corner)
      center += quad[corner]*0.25;
    for(int bar = -3; bar <= 3; ++bar) {
      int barY = int(center.y + bar*12);
      for(int y = barY; y < barY + 4 && y < height; ++y) {
        if(y < 0) continue;
        for(int x = int(center.x) - 60; x < int(center.x) + 60; ++x) {
          if(x < 0 || x >= width) continue;
          unsigned char* pixel = bytes + (size_t(y)*width + x)*4;
          if(pixel[0] > 200) { pixel[0] = 30;  pixel[1] = 30;  pixel[2] = 30; }
        }
      }
    }
  }
  return pixels;
}

static void checkQuadNear(const Point found[4], const Point expected[4], real tolerance, const char* what)
{
  for(int ii = 0; ii < 4; ++ii) {
    if(!(std::abs(found[ii].x - expected[ii].x) <= tolerance
        && std::abs(found[ii].y - expected[ii].y) <= tolerance)) {
      ++nChecksFailed;
      printf("FAIL: %s - corner %d at %g,%g, expected %g,%g\n", what, ii,
          double(found[ii].x), double(found[ii].y), double(expected[ii].x), double(expected[ii].y));
      return;
    }
  }
}

static void testQuadDetect()
{
  const int width = 600, height = 450;
  // Detection runs on a downscaled copy, so some slop is expected - but the least squares refit in
  //  quaddetect should keep it well under a downscaled pixel's worth.  Kept tight deliberately: a loose
  //  bound here would let an angular regression through, and a small angular error at the middle of an
  //  edge becomes a large corner error at its ends.
  const real tolerance = 4;

  // 1. an axis-aligned page
  {
    const Point expected[4] =
        { Point(90, 70), Point(510, 70), Point(510, 380), Point(90, 380) };
    std::vector<unsigned int> photo = makePhotoOfPage(width, height, expected, false);
    Point found[4];
    checkTrue(detectDocumentQuad(photo.data(), width, height, found), "should detect an axis-aligned page");
    checkQuadNear(found, expected, tolerance, "axis-aligned page");
  }

  // 2. a page photographed at an angle - the case the whole feature exists for
  {
    const Point expected[4] =
        { Point(110, 60), Point(505, 105), Point(470, 390), Point(75, 340) };
    std::vector<unsigned int> photo = makePhotoOfPage(width, height, expected, false);
    Point found[4];
    checkTrue(detectDocumentQuad(photo.data(), width, height, found), "should detect a skewed page");
    checkQuadNear(found, expected, tolerance, "skewed page");
  }

  // 3. the same page with text on it: the detector must still return the page outline, not a text block
  {
    const Point expected[4] =
        { Point(110, 60), Point(505, 105), Point(470, 390), Point(75, 340) };
    std::vector<unsigned int> photo = makePhotoOfPage(width, height, expected, true);
    Point found[4];
    checkTrue(detectDocumentQuad(photo.data(), width, height, found), "should detect a page with text");
    checkQuadNear(found, expected, tolerance, "page with text");
  }

  // 4. nothing to find: a blank image must be refused rather than guessed at
  {
    std::vector<unsigned int> blank(size_t(width)*height, 0xFF808080u);
    Point found[4] = { Point(1,1), Point(2,2), Point(3,3), Point(4,4) };
    const Point untouched[4] = { Point(1,1), Point(2,2), Point(3,3), Point(4,4) };
    checkTrue(!detectDocumentQuad(blank.data(), width, height, found), "blank image should not detect");
    checkQuadNear(found, untouched, 0, "failed detection should leave the quad alone");
  }

  // 5. a page too small to be the subject of the photo should be refused, not returned
  {
    const Point tiny[4] = { Point(280, 200), Point(340, 200), Point(340, 250), Point(280, 250) };
    std::vector<unsigned int> photo = makePhotoOfPage(width, height, tiny, false);
    Point found[4];
    checkTrue(!detectDocumentQuad(photo.data(), width, height, found), "a tiny page should be refused");
  }

  // 6. the fallback quad
  {
    Point fallback[4];
    defaultDocumentQuad(400, 300, 0.1, fallback);
    checkTrue(fallback[0] == Point(40, 30) && fallback[2] == Point(360, 270), "default quad should inset");
    checkTrue(isConvexQuad(fallback), "default quad should be convex");
  }

  // 7. a detected quad must be usable as-is by the rest of the pipeline
  {
    const Point expected[4] =
        { Point(110, 60), Point(505, 105), Point(470, 390), Point(75, 340) };
    std::vector<unsigned int> photo = makePhotoOfPage(width, height, expected, false);
    Point found[4];
    if(detectDocumentQuad(photo.data(), width, height, found)) {
      checkTrue(isConvexQuad(found), "a detected quad should be convex");
      int dstw = 0, dsth = 0;
      quadOutputSize(found, 1200, &dstw, &dsth);
      checkTrue(dstw > 0 && dsth > 0, "a detected quad should give a usable output size");
      std::vector<unsigned int> flattened(size_t(dstw)*dsth, 0u);
      warpQuadRGBA(photo.data(), width, height, flattened.data(), dstw, dsth, found);
      // the flattened page should be the bright page, not the dark background
      const unsigned char* bytes = (const unsigned char*)flattened.data();
      int centerValue = bytes[(size_t(dsth/2)*dstw + dstw/2)*4];
      checkTrue(centerValue > 200, "flattening a detected quad should give the page, not the background");
    }
  }
}

// Realistic photos for quad detection.  The plain test pages above are a bright quad on a flat dark
//  background, which every detector gets right - including one that the user reported "does not work at
//  all" on real iPad photos.  What real photos add, and what each scene below exercises:
//  - a background with its own straight lines (plank seams, a checked tablecloth, a laptop edge): any
//    "take the outermost line" rule picks those instead of the page
//  - low contrast between the page and a light desk
//  - a soft shadow across the page, ruled lines and handwriting: edges inside the page
//  - uneven light, sensor noise and JPEG blocking
// The scenes are drawn procedurally (no fixture files) and deterministically, from a fixed seed.

struct SceneRandom {
  uint32_t state;
  explicit SceneRandom(uint32_t seed) : state(seed*2654435761u + 1) {}
  float uniform() {  // xorshift32, [0, 1)
    state ^= state << 13;  state ^= state >> 17;  state ^= state << 5;
    return (state >> 8)*(1.0f/16777216.0f);
  }
  float gauss() {  // sum of uniforms is close enough to normal for sensor noise
    return (uniform() + uniform() + uniform() + uniform() - 2.0f)*1.732f;
  }
};

enum SceneBackground { WOOD_TABLE, CHECKED_CLOTH, LIGHT_DESK, WHITE_DESK, DARK_FABRIC, CREAM_DESK };

struct PhotoScene {
  Point page[4];
  SceneBackground background = WOOD_TABLE;
  bool handwriting = true;
  bool handShadow = false;   // a soft shadow (hand, phone, tablet) across part of the page
  bool laptopEdge = false;   // a dark straight-edged object outside the page
  bool pen = false;
  bool tableEdge = false;    // the far edge of the table across the top of the photo, wall behind it
  bool secondSheet = false;  // another sheet of paper, half out of frame at the left
  bool finger = false;       // a fingertip holding the page down, covering part of one edge
  Point fingerTip;           // where the fingertip ends, in photo pixels
  Point fingerDir;           // unit vector from the tip back toward the hand (out of the frame)
  float lightFalloff = 0.25f;  // brightness lost from one corner of the photo to the opposite one
  float noiseSigma = 4;
  int jpegQuality = 0;       // 0 skips the JPEG round trip
  uint32_t seed = 1;
};

struct SceneColor { float r, g, b; };

static SceneColor mixColor(SceneColor a, SceneColor b, float t)
{
  return { a.r + (b.r - a.r)*t, a.g + (b.g - a.g)*t, a.b + (b.b - a.b)*t };
}

static float clamp01(float value) { return std::min(1.0f, std::max(0.0f, value)); }

static SceneColor sceneBackground(const PhotoScene& scene, float x, float y)
{
  switch(scene.background) {
  case WOOD_TABLE: {
    // grain running along y, and plank seams every 260 px: long straight lines that are not the page
    float grain = std::sin(0.05f*(x + 22*std::sin(y*0.004f))) + 0.5f*std::sin(0.31f*x + 3*std::sin(y*0.01f));
    SceneColor wood = { 150 + 14*grain, 102 + 10*grain, 62 + 6*grain };
    float seam = std::abs(std::fmod(x + 0.05f*y + 1000, 260.0f) - 130);
    if(seam > 126) wood = mixColor(wood, SceneColor{60, 38, 22}, 0.8f);
    return wood;
  }
  case CHECKED_CLOTH: {
    // gingham turned 8 degrees: two families of strong straight lines, nearly parallel to the page edges
    float cosA = 0.990f, sinA = 0.139f;
    float u = x*cosA + y*sinA, v = -x*sinA + y*cosA;
    int stripeU = int(std::floor(u/70)) & 1, stripeV = int(std::floor(v/70)) & 1;
    float red = 0.35f*(stripeU + stripeV);
    return mixColor(SceneColor{235, 230, 225}, SceneColor{170, 30, 40}, red);
  }
  case CREAM_DESK:
    return { 230, 226, 214 };  // a desk the colour of the paper: almost no step at the page edge
  case LIGHT_DESK:
    return { 196, 198, 200 };  // clearly darker than the paper, but only just
  case WHITE_DESK:
    return { 222, 223, 225 };  // nearly as bright as the paper: the outline is mostly its shadow
  case DARK_FABRIC: default: {
    float weave = std::sin(1.3f*x)*std::sin(1.1f*y);
    return { 52 + 8*weave, 56 + 8*weave, 70 + 8*weave };
  }
  }
}

// paper at page coordinates (u, v) in [0,1]: ruled lines, a margin, and words of "handwriting"
static SceneColor scenePaper(const PhotoScene& scene, float u, float v)
{
  SceneColor paper = { 240, 238, 230 };
  const float lineSpacing = 1/32.0f;
  if(v > 0.1f) {
    float lineOffset = std::fmod(v - 0.1f, lineSpacing);
    float distance = std::min(lineOffset, lineSpacing - lineOffset);
    paper = mixColor(paper, SceneColor{150, 185, 225}, 0.8f*clamp01(1 - distance/0.0012f));
  }
  paper = mixColor(paper, SceneColor{225, 120, 120}, 0.7f*clamp01(1 - std::abs(u - 0.12f)/0.0015f));
  if(scene.handwriting && v > 0.1f && v < 0.85f && u > 0.15f && u < 0.9f) {
    int lineIndex = int((v - 0.1f)/lineSpacing);
    float withinLine = (v - 0.1f)/lineSpacing - lineIndex;
    // words are runs along u, a hash of line and word index deciding which runs are ink
    int wordIndex = int(u*14);
    uint32_t hash = (uint32_t(lineIndex)*73856093u) ^ (uint32_t(wordIndex)*19349663u) ^ scene.seed;
    hash = hash*2654435761u;
    bool isWord = (hash >> 28) < 11 && lineIndex % 5 != 4;
    float stroke = std::sin(u*900 + lineIndex)*0.5f + 0.5f;  // letters: ink comes and goes along the word
    if(isWord && withinLine > 0.35f && withinLine < 0.9f && stroke > 0.55f)
      paper = mixColor(paper, SceneColor{35, 40, 80}, 0.9f);
  }
  return paper;
}

// distance inside a convex quad (negative outside), for soft shadows
static float signedDistanceInQuad(const Point quad[4], Point point)
{
  float inside = 1e9f;
  for(int corner = 0; corner < 4; ++corner) {
    Point edge = quad[(corner + 1) % 4] - quad[corner];
    float distance = float(cross(edge, point - quad[corner])/edge.dist());
    inside = std::min(inside, distance);
  }
  return inside;
}

static bool pointInQuad(const Point quad[4], Point point) { return signedDistanceInQuad(quad, point) >= 0; }

static std::vector<unsigned int> makeScenePhoto(int width, int height, const PhotoScene& scene)
{
  std::vector<unsigned int> pixels(size_t(width)*height);
  unsigned char* bytes = (unsigned char*)pixels.data();
  Transform3D photoToPage = Transform3D::quadToUnit(scene.page);
  SceneRandom random(scene.seed);
  // straight-edged clutter: a laptop entering from the right, and a pen lying on the table
  Point laptop[4] = { Point(width*0.93, -50), Point(width + 50.0, -50), Point(width + 50.0, height + 50.0),
      Point(width*0.90, height + 50.0) };
  Point secondSheet[4] = { Point(-300, height*0.55), Point(width*0.1, height*0.5),
      Point(width*0.14, height*0.85), Point(-260, height*0.9) };
  Point penCenter(width*0.12, height*0.9);
  Point penAxis(0.94, -0.34);
  Point penNormal(-penAxis.y, penAxis.x);
  Point penQuad[4] = { penCenter - penAxis*180 - penNormal*7, penCenter + penAxis*180 - penNormal*7,
      penCenter + penAxis*180 + penNormal*7, penCenter - penAxis*180 + penNormal*7 };
  float diagonal = std::sqrt(float(width*width + height*height));
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      Point center(x + 0.5, y + 0.5);
      SceneColor background = sceneBackground(scene, center.x, center.y);
      // drop shadow: the page casts a soft shadow down and to the right
      float shadowDepth = signedDistanceInQuad(scene.page, center - Point(9, 12));
      background = mixColor(background, SceneColor{0, 0, 0}, 0.3f*clamp01((shadowDepth + 14)/20));
      if(scene.tableEdge && center.y < 0.07*center.x + height*0.08)
        background = { 205, 196, 180 };  // a beige wall, well lit, behind a straight table edge
      if(scene.secondSheet && pointInQuad(secondSheet, center))
        background = scenePaper(scene, 0.5f, 0.05f);
      if(scene.laptopEdge && pointInQuad(laptop, center))
        background = { 70, 72, 78 };
      if(scene.pen && pointInQuad(penQuad, center))
        background = { 30, 40, 110 };
      // page coverage from a 2x2 grid, so the outline is anti-aliased like a real lens would draw it
      int covered = 0;
      for(int sub = 0; sub < 4; ++sub)
        covered += pointInQuad(scene.page, Point(x + 0.25 + 0.5*(sub & 1), y + 0.25 + 0.5*(sub >> 1)));
      SceneColor color = background;
      if(covered > 0) {
        Point pageCoord = photoToPage.map(center);
        SceneColor paper = scenePaper(scene, float(clamp01(float(pageCoord.x))), float(clamp01(float(pageCoord.y))));
        color = mixColor(background, paper, covered/4.0f);
      }
      if(scene.finger) {
        // a capsule from the tip back out of the frame, skin coloured, with a soft shadow beside it
        Point fromTip = center - scene.fingerTip;
        real along = std::max(real(0), dot(fromTip, scene.fingerDir));
        real across = (fromTip - scene.fingerDir*along).dist();
        const real fingerRadius = 42;
        if(across < fingerRadius)
          color = mixColor(SceneColor{214, 160, 130}, SceneColor{150, 100, 80}, float(across/fingerRadius)*0.6f);
        else if(across < fingerRadius + 30)
          color = mixColor(color, SceneColor{0, 0, 0}, 0.25f*float(1 - (across - fingerRadius)/30));
      }
      // uneven light: falloff across the frame, a vignette, and optionally a soft shadow over the page
      float light = 1 - scene.lightFalloff*(0.6f*x/width + 0.4f*y/height);
      float radius = float((center - Point(width/2.0, height/2.0)).dist())/(diagonal/2);
      light *= 1 - 0.2f*radius*radius;
      if(scene.handShadow) {
        float across = float(center.x*0.8 + center.y*0.6) - 0.75f*(width*0.8f + height*0.6f);
        light *= 1 - 0.4f*clamp01((across + 25)/50);
      }
      unsigned char* pixel = bytes + (size_t(y)*width + x)*4;
      float channels[3] = { color.r, color.g, color.b };
      for(int channel = 0; channel < 3; ++channel) {
        float value = channels[channel]*light + scene.noiseSigma*random.gauss();
        pixel[channel] = (unsigned char)std::min(255.0f, std::max(0.0f, value + 0.5f));
      }
      pixel[3] = 255;
    }
  }
  if(scene.jpegQuality > 0) {
    std::vector<unsigned char> encoded;
    stbi_write_jpg_to_func([](void* context, void* data, int size) {
      auto* output = static_cast<std::vector<unsigned char>*>(context);
      output->insert(output->end(), (unsigned char*)data, (unsigned char*)data + size);
    }, &encoded, width, height, 4, pixels.data(), scene.jpegQuality);
    int decodedWidth = 0, decodedHeight = 0;
    unsigned char* decoded = stbi_load_from_memory(encoded.data(), int(encoded.size()),
        &decodedWidth, &decodedHeight, NULL, 4);
    if(decoded && decodedWidth == width && decodedHeight == height)
      memcpy(pixels.data(), decoded, pixels.size()*4);
    stbi_image_free(decoded);
  }
  return pixels;
}

#ifdef SCANTEST_MAIN
// SCANTEST_DUMP=dir writes each scene with the expected (green) and detected (red) corners, for tuning
static void dumpScene(const char* name, std::vector<unsigned int> pixels, int width, int height,
    const Point expected[4], const Point found[4], bool detected)
{
  const char* directory = getenv("SCANTEST_DUMP");
  if(!directory)
    return;
  auto mark = [&](Point corner, unsigned int abgr) {
    for(int dy = -6; dy <= 6; ++dy) {
      for(int dx = -6; dx <= 6; ++dx) {
        int x = int(corner.x) + dx, y = int(corner.y) + dy;
        if(x >= 0 && y >= 0 && x < width && y < height && (std::abs(dx) < 2 || std::abs(dy) < 2))
          pixels[size_t(y)*width + x] = abgr;
      }
    }
  };
  for(int ii = 0; ii < 4; ++ii) {
    mark(expected[ii], 0xFF00FF00u);
    if(detected)
      mark(found[ii], 0xFF0000FFu);
  }
  char path[1024];
  snprintf(path, sizeof(path), "%s/%s.png", directory, name);
  stbi_write_png(path, width, height, 4, pixels.data(), width*4);
}
#else
static void dumpScene(const char*, std::vector<unsigned int>, int, int, const Point*, const Point*, bool) {}
#endif

static void testQuadDetectRealistic()
{
  // a portrait photo, as an iPad held over a portrait page takes it
  const int width = 1200, height = 1600;
  // one and a half percent of the long edge: about one fingertip of correction on the iPad
  const real tolerance = 24;
  struct NamedScene { const char* name; PhotoScene scene; };
  std::vector<NamedScene> scenes;

  {  // wood table with plank seams on both sides of the page, mild perspective
    PhotoScene scene;
    const Point page[4] = { Point(230, 210), Point(990, 250), Point(1020, 1360), Point(170, 1330) };
    std::copy(page, page + 4, scene.page);
    scene.jpegQuality = 80;
    scenes.push_back({"wood", scene});
  }
  {  // checked tablecloth, page rotated about 10 degrees
    PhotoScene scene;
    const Point page[4] = { Point(300, 170), Point(1050, 300), Point(900, 1420), Point(140, 1290) };
    std::copy(page, page + 4, scene.page);
    scene.background = CHECKED_CLOTH;
    scene.jpegQuality = 70;
    scene.seed = 2;
    scenes.push_back({"cloth", scene});
  }
  {  // a white desk: the page is barely brighter, and a hand shadow falls across it
    PhotoScene scene;
    const Point page[4] = { Point(210, 190), Point(1000, 170), Point(1050, 1400), Point(160, 1430) };
    std::copy(page, page + 4, scene.page);
    scene.background = WHITE_DESK;
    scene.handShadow = true;
    scene.jpegQuality = 80;
    scene.seed = 7;
    scenes.push_back({"whitedesk", scene});
  }
  {  // the table's far edge and the wall behind it across the top: a long straight line outside the page
    PhotoScene scene;
    const Point page[4] = { Point(240, 330), Point(980, 300), Point(1060, 1440), Point(180, 1480) };
    std::copy(page, page + 4, scene.page);
    scene.background = LIGHT_DESK;
    scene.tableEdge = true;
    scene.jpegQuality = 75;
    scene.seed = 8;
    scenes.push_back({"tableedge", scene});
  }
  {  // a light desk - low contrast - with a hand shadow across the bottom of the page
    PhotoScene scene;
    const Point page[4] = { Point(190, 160), Point(1010, 190), Point(1040, 1420), Point(150, 1400) };
    std::copy(page, page + 4, scene.page);
    scene.background = LIGHT_DESK;
    scene.handShadow = true;
    scene.jpegQuality = 75;
    scene.seed = 3;
    scenes.push_back({"desk", scene});
  }
  {  // dark fabric, strong keystone (top edge further away), a laptop and a pen next to the page
    PhotoScene scene;
    const Point page[4] = { Point(330, 300), Point(880, 290), Point(1030, 1450), Point(150, 1470) };
    std::copy(page, page + 4, scene.page);
    scene.background = DARK_FABRIC;
    scene.laptopEdge = true;
    scene.pen = true;
    scene.noiseSigma = 7;
    scene.jpegQuality = 60;
    scene.seed = 4;
    scenes.push_back({"fabric", scene});
  }
  {  // the page filling nearly the whole frame, as when the iPad is held close
    PhotoScene scene;
    const Point page[4] = { Point(60, 70), Point(1150, 50), Point(1160, 1540), Point(40, 1560) };
    std::copy(page, page + 4, scene.page);
    scene.lightFalloff = 0.4f;
    scene.jpegQuality = 80;
    scene.seed = 5;
    scenes.push_back({"close", scene});
  }
  {  // wood again, with every distraction: laptop, pen, shadow, heavy noise and JPEG
    PhotoScene scene;
    const Point page[4] = { Point(260, 280), Point(960, 230), Point(1000, 1290), Point(220, 1340) };
    std::copy(page, page + 4, scene.page);
    scene.laptopEdge = true;
    scene.pen = true;
    scene.handShadow = true;
    scene.tableEdge = true;
    scene.secondSheet = true;
    scene.noiseSigma = 8;
    scene.jpegQuality = 55;
    scene.seed = 6;
    scenes.push_back({"cluttered", scene});
  }
  {  // a fingertip holding the page down, covering a stretch of the bottom edge
    PhotoScene scene;
    const Point page[4] = { Point(220, 200), Point(1000, 230), Point(1030, 1400), Point(170, 1380) };
    std::copy(page, page + 4, scene.page);
    scene.background = LIGHT_DESK;
    scene.finger = true;
    scene.fingerTip = Point(640, 1340);
    scene.fingerDir = Point(0.0, 1.0);
    scene.jpegQuality = 75;
    scene.seed = 9;
    scenes.push_back({"finger", scene});
  }
  {  // a desk the color of the paper: the outline is little more than the page's drop shadow
    PhotoScene scene;
    const Point page[4] = { Point(200, 220), Point(990, 180), Point(1050, 1390), Point(150, 1420) };
    std::copy(page, page + 4, scene.page);
    scene.background = CREAM_DESK;
    scene.jpegQuality = 80;
    scene.seed = 10;
    scenes.push_back({"cream", scene});
  }

  for(const NamedScene& named : scenes) {
#ifdef SCANTEST_MAIN
    // SCANTEST_ONLY=name runs just that scene, for tuning
    if(getenv("SCANTEST_ONLY") && strcmp(getenv("SCANTEST_ONLY"), named.name) != 0)
      continue;
#endif
    std::vector<unsigned int> photo = makeScenePhoto(width, height, named.scene);
    Point found[4];
    auto start = std::chrono::steady_clock::now();
    bool detected = detectDocumentQuad(photo.data(), width, height, found);
    double elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    dumpScene(named.name, photo, width, height, named.scene.page, found, detected);
#ifdef SCANTEST_MAIN
    // per scene: detection time and worst corner error as a fraction of the long image side
    real worstError = 0;
    for(int ii = 0; ii < 4 && detected; ++ii)
      worstError = std::max(worstError, (found[ii] - named.scene.page[ii]).dist());
    printf("   %-10s %s in %.1f ms, worst corner off by %.1f%% of the image\n", named.name,
        detected ? "found" : "MISSED", elapsedMs, double(100*worstError/std::max(width, height)));
#else
    (void)elapsedMs;
#endif
    char what[128];
    snprintf(what, sizeof(what), "should detect the page in a realistic photo (%s)", named.name);
    checkTrue(detected, what);
    if(detected) {
      snprintf(what, sizeof(what), "realistic photo (%s)", named.name);
      checkQuadNear(found, named.scene.page, tolerance, what);
    }
  }

  // a photo of the table alone: background lines must not be passed off as a page
  {
    PhotoScene scene;
    const Point offscreen[4] = { Point(-900, -900), Point(-800, -900), Point(-800, -800), Point(-900, -800) };
    std::copy(offscreen, offscreen + 4, scene.page);
    scene.jpegQuality = 80;
    std::vector<unsigned int> photo = makeScenePhoto(width, height, scene);
    Point found[4];
    bool detected = detectDocumentQuad(photo.data(), width, height, found);
    dumpScene("nopage", photo, width, height, offscreen, found, detected);
    checkTrue(!detected, "a photo of an empty wooden table should not detect a page");
  }
}

// Corner precision on a full size photo.  Detection runs on a ~480 px copy; its line refit there is already
//  sub-pixel in working pixels (0.39 px here), and the full resolution refit takes it to ~0.06 px.  On noisy
//  or low contrast photos the gap is larger (see document-scanning.md).
static void testQuadDetectPrecision()
{
  const int width = 2400, height = 3200;
  PhotoScene scene;
  const Point page[4] = { Point(431.3, 402.7), Point(2003.9, 455.2), Point(2071.4, 2786.6), Point(337.8, 2741.1) };
  std::copy(page, page + 4, scene.page);
  scene.background = DARK_FABRIC;
  scene.noiseSigma = 5;
  scene.jpegQuality = 85;
  scene.seed = 11;
  std::vector<unsigned int> photo = makeScenePhoto(width, height, scene);
  Point found[4];
  bool detected = detectDocumentQuad(photo.data(), width, height, found);
  checkTrue(detected, "should detect the page in a full size photo");
  real worstError = 0;
  for(int ii = 0; ii < 4 && detected; ++ii)
    worstError = std::max(worstError, (found[ii] - page[ii]).dist());
#ifdef SCANTEST_MAIN
  printf("   full size  worst corner off by %.2f px\n", double(worstError));
#endif
  checkTrue(detected && worstError <= 0.25, "full size corners should be within a quarter pixel");
}

// --- curved sides (warpBentQuadRGBA; document-scanning.md "Curved pages")

// the flat page the bent photo is made of: dark grid lines GRID_LINE_WIDTH wide every GRID_SPACING px
static const int GRID_SPACING = 50;
static const real GRID_LINE_WIDTH = 3;
static bool onGridLine(real x, real y)
{
  real fromColumn = std::abs(x - GRID_SPACING*std::round(x/GRID_SPACING));
  real fromRow = std::abs(y - GRID_SPACING*std::round(y/GRID_SPACING));
  return fromColumn < GRID_LINE_WIDTH/2 || fromRow < GRID_LINE_WIDTH/2;
}

// (u, v) with bentUnitPoint(bend, u, v) == target, by Newton's method from target itself (the patch is close
//  to the identity for any sensible bend); false if it does not converge
static bool invertBentUnitPoint(const real bend[4], const real shift[4], Point target, Point* unitPoint)
{
  Point guess = target;
  const real step = real(1e-5);
  for(int iteration = 0; iteration < 20; ++iteration) {
    Point residual = bentUnitPoint(bend, shift, guess.x, guess.y) - target;
    if(std::abs(residual.x) < 1e-10 && std::abs(residual.y) < 1e-10) {
      *unitPoint = guess;
      return true;
    }
    Point here = bentUnitPoint(bend, shift, guess.x, guess.y);
    Point alongU = (bentUnitPoint(bend, shift, guess.x + step, guess.y) - here)*(1/step);
    Point alongV = (bentUnitPoint(bend, shift, guess.x, guess.y + step) - here)*(1/step);
    real det = alongU.x*alongV.y - alongV.x*alongU.y;
    if(det == 0)
      return false;
    guess.x -= (alongV.y*residual.x - alongV.x*residual.y)/det;
    guess.y -= (-alongU.y*residual.x + alongU.x*residual.y)/det;
  }
  return false;
}

// a photo of the flat grid page bent so that its outline is quad with these bends, on a dark background:
//  each photo sample is pulled back through the homography and the inverse Coons patch to the flat page
static std::vector<unsigned int> makeBentGridPhoto(int width, int height, const Point quad[4], const real bend[4],
    const real shift[4], int pagew, int pageh)
{
  Transform3D photoToUnit = Transform3D::quadToUnit(quad);
  const int SUB = 3;
  std::vector<unsigned int> pixels(size_t(width)*height);
  for(int y = 0; y < height; ++y) {
    for(int x = 0; x < width; ++x) {
      real grey = 0;
      for(int sample = 0; sample < SUB*SUB; ++sample) {
        Point photoPoint(x + (sample % SUB + real(0.5))/SUB, y + (sample/SUB + real(0.5))/SUB);
        Point unitPoint;
        bool onPage = invertBentUnitPoint(bend, shift, photoToUnit.map(photoPoint), &unitPoint)
            && unitPoint.x >= 0 && unitPoint.x <= 1 && unitPoint.y >= 0 && unitPoint.y <= 1;
        grey += !onPage ? 60 : onGridLine(unitPoint.x*pagew, unitPoint.y*pageh) ? 20 : 240;
      }
      unsigned char value = (unsigned char)(grey/(SUB*SUB) + real(0.5));
      unsigned char* bytes = (unsigned char*)&pixels[size_t(y)*width + x];
      bytes[0] = value;  bytes[1] = value;  bytes[2] = value;  bytes[3] = 255;
    }
  }
  return pixels;
}

// how far the flattened grid's lines are from where the flat page has them: the darkness centroid across
//  each line, sampled along it away from the crossing lines; 999 where a line is not found at all
static real gridLineDeviation(const std::vector<unsigned int>& pixels, int width, int height)
{
  const int WINDOW = 15;
  real worst = 0;
  for(int vertical = 0; vertical < 2; ++vertical) {
    int lineCount = (vertical ? width : height)/GRID_SPACING;
    int alongLength = vertical ? height : width;
    for(int line = 1; line < lineCount; ++line) {
      int expected = line*GRID_SPACING;
      for(int along = GRID_SPACING/2; along < alongLength; along += GRID_SPACING/2) {
        if(along % GRID_SPACING == 0)
          continue;  // on a crossing line
        real darkness = 0, weighted = 0;
        for(int across = expected - WINDOW; across <= expected + WINDOW; ++across) {
          int x = vertical ? across : along, y = vertical ? along : across;
          if(x < 0 || y < 0 || x >= width || y >= height)
            continue;
          real dark = 255 - pixelAt(pixels, width, x, y)[0];
          darkness += dark;
          weighted += dark*(across + real(0.5));
        }
        real deviation = darkness < 255 ? 999 : std::abs(weighted/darkness - expected);
        worst = std::max(worst, deviation);
      }
    }
  }
  return worst;
}

static void testBentWarp()
{
  // 1. every bend 0: the Coons patch is the identity and the outline is the quad
  {
    const real noBends[4] = {0, 0, 0, 0};
    checkPointNear(bentUnitPoint(noBends, NULL, real(0.3), real(0.7)), Point(real(0.3), real(0.7)), 1e-12,
        "straight sides: the patch is the identity");
    std::vector<Point> outline;
    bentQuadOutline(PERSPECTIVE_QUAD, noBends, NULL, 16, &outline);
    checkTrue(outline.size() == 5, "straight sides: the outline is the four corners, closed");
    for(int corner = 0; corner < 4 && corner < int(outline.size()); ++corner)
      checkPointNear(outline[corner], PERSPECTIVE_QUAD[corner], 1e-9, "straight outline corner");
    int straightWidth = 0, straightHeight = 0, bentWidth = 0, bentHeight = 0;
    quadOutputSize(PERSPECTIVE_QUAD, 2200, &straightWidth, &straightHeight);
    bentQuadOutputSize(PERSPECTIVE_QUAD, noBends, NULL, 2200, &bentWidth, &bentHeight);
    checkTrue(straightWidth == bentWidth && straightHeight == bentHeight, "straight sides: same output size");
  }

  // 2. straight sides through the per-pixel path give the homography's pixels (rounding only)
  {
    const int srcw = 700, srch = 800;
    std::vector<unsigned int> source(size_t(srcw)*srch);
    for(int y = 0; y < srch; ++y) {
      for(int x = 0; x < srcw; ++x) {
        unsigned char* bytes = (unsigned char*)&source[size_t(y)*srcw + x];
        bytes[0] = (unsigned char)((x*7 + y*3) & 255);
        bytes[1] = ((x/9 + y/7) & 1) ? 230 : 25;  // a checker, so any misplaced sample shows
        bytes[2] = (unsigned char)((x*y) & 255);
        bytes[3] = 255;
      }
    }
    const real noBends[4] = {0, 0, 0, 0};
    for(int dstScale = 0; dstScale < 2; ++dstScale) {
      const int dstw = dstScale ? 230 : 460, dsth = dstScale ? 300 : 600;  // supersampled and not
      ThreadPool pool(0);
      std::vector<unsigned int> homography(size_t(dstw)*dsth), coons(size_t(dstw)*dsth);
      warpQuadRGBA(source.data(), srcw, srch, homography.data(), dstw, dsth, PERSPECTIVE_QUAD, &pool);
      warpBentQuadRGBA(source.data(), srcw, srch, coons.data(), dstw, dsth, PERSPECTIVE_QUAD, noBends, NULL, 0, &pool);
      int maxDiff = 0;
      const unsigned char* homographyBytes = (const unsigned char*)homography.data();
      const unsigned char* coonsBytes = (const unsigned char*)coons.data();
      for(size_t ii = 0; ii < homography.size()*4; ++ii)
        maxDiff = std::max(maxDiff, std::abs(int(homographyBytes[ii]) - int(coonsBytes[ii])));
      checkTrue(maxDiff <= 1, "straight sides: the bent warp must give the homography's pixels");
      if(maxDiff > 1)
        printf("  bent vs homography max channel difference %d\n", maxDiff);
    }
  }

  // 3. a handle dragged to where a bend and shift put it gives them back; both are clamped
  {
    const real bends[4] = { real(0.08), real(-0.05), real(0.12), real(0.03) };
    const real shifts[4] = { real(0.15), real(-0.2), real(0), real(0.3) };
    for(int edge = 0; edge < 4; ++edge) {
      Point handle = edgeHandlePoint(PERSPECTIVE_QUAD, bends, shifts, edge);
      real bend = 99, shift = 99;
      checkTrue(edgeHandleForPoint(PERSPECTIVE_QUAD, edge, handle, &bend, &shift), "handle on the page is accepted");
      checkNear(bend, bends[edge], 1e-6, "handle -> bend round trip");
      checkNear(shift, shifts[edge], 1e-6, "handle -> shift round trip");
    }
    // a side's handle is on the side's curve, at its peak
    for(int edge = 0; edge < 4; ++edge) {
      std::vector<Point> outline;
      bentQuadOutline(PERSPECTIVE_QUAD, bends, shifts, 400, &outline);
      Point handle = edgeHandlePoint(PERSPECTIVE_QUAD, bends, shifts, edge);
      real nearest = 1e9;
      for(int i = edge*400; i <= (edge + 1)*400; ++i)
        nearest = std::min(nearest, outline[i].dist(handle));
      checkTrue(nearest < 1, "a side's handle lies on its curve");
    }
    Point farOut = edgeHandlePoint(PERSPECTIVE_QUAD, bends, shifts, EDGE_TOP) + Point(5000, -5000);
    real bend = 0, shift = 0;
    if(edgeHandleForPoint(PERSPECTIVE_QUAD, EDGE_TOP, farOut, &bend, &shift)) {
      checkNear(bend, MAX_EDGE_BEND, 1e-9, "bend clamped");
      checkNear(shift, MAX_EDGE_SHIFT, 1e-9, "shift clamped");
    }
    // centred: the old single parabola; shifted: the peak moves but no point slides along its side
    checkNear(edgeBow(real(0.3), 0), 4*real(0.3)*real(0.7), 1e-12, "centred bow is 4t(1-t)");
    checkNear(edgeBow(real(0.7), real(0.2)), 1, 1e-12, "shifted bow peaks at the handle");
    checkNear(bentUnitPoint(bends, shifts, real(0.37), 0).x, real(0.37), 1e-12, "a bent side moves only across");
  }

  // 4. a grid page bent along all four sides (a book page: top and bottom bowed, sides less) and photographed
  //    in perspective must come back with straight grid lines; the plain homography must not, or this
  //    fixture would not be testing anything
  {
    const int pagew = 800, pageh = 600, photow = 1000, photoh = 800;
    const Point quad[4] = { Point(140, 150), Point(880, 110), Point(930, 690), Point(90, 640) };
    const real bends[4] = { real(0.07), real(0.04), real(0.05), real(-0.03) };
    // the top's peak off to the right (a page curling up toward the spine), the left side's toward the top
    const real shifts[4] = { real(0.25), 0, real(-0.1), real(-0.3) };
    std::vector<unsigned int> photo = makeBentGridPhoto(photow, photoh, quad, bends, shifts, pagew, pageh);
    std::vector<unsigned int> flattened(size_t(pagew)*pageh), straightOnly(size_t(pagew)*pageh);
    std::vector<unsigned int> centredOnly(size_t(pagew)*pageh);
    ThreadPool pool(0);
    warpBentQuadRGBA(photo.data(), photow, photoh, flattened.data(), pagew, pageh, quad, bends, shifts, 0, &pool);
    // the same bends with every handle in the middle must not do: the shifts are what this fixture checks
    warpBentQuadRGBA(photo.data(), photow, photoh, centredOnly.data(), pagew, pageh, quad, bends, NULL, 0, &pool);
    warpQuadRGBA(photo.data(), photow, photoh, straightOnly.data(), pagew, pageh, quad, &pool);
    real bentDeviation = gridLineDeviation(flattened, pagew, pageh);
    real straightDeviation = gridLineDeviation(straightOnly, pagew, pageh);
    real centredDeviation = gridLineDeviation(centredOnly, pagew, pageh);
    printf("bent grid: lines off by at most %.2f px flattened with the curves, %.2f px with the homography\n",
        double(bentDeviation), double(straightDeviation));
    checkTrue(bentDeviation < 1.0, "a bent grid page flattened with its curves must have straight lines");
    checkTrue(straightDeviation > 5, "the plain homography must leave the bent grid's lines bent");
    printf("  with every handle centred: %.2f px\n", double(centredDeviation));
    checkTrue(centredDeviation > 2, "ignoring the handles' shifts must leave the grid's lines bent");
#ifdef SCANTEST_MAIN
    if(getenv("SCANTEST_DUMP")) {
      std::string dir = getenv("SCANTEST_DUMP");
      stbi_write_png((dir + "/bent-photo.png").c_str(), photow, photoh, 4, photo.data(), photow*4);
      stbi_write_png((dir + "/bent-flattened.png").c_str(), pagew, pageh, 4, flattened.data(), pagew*4);
      stbi_write_png((dir + "/bent-homography.png").c_str(), pagew, pageh, 4, straightOnly.data(), pagew*4);
    }
#endif
  }

#ifdef SCANTEST_MAIN
  // 5. timing on a 12 MP photo at output size (only standalone, it is a measurement rather than a check)
  {
    const int srcw = 4000, srch = 3000;
    std::vector<unsigned int> source(size_t(srcw)*srch);
    for(size_t ii = 0; ii < source.size(); ++ii)
      source[ii] = 0xff000000u | (unsigned int)(ii*2654435761u >> 8);
    const Point quad[4] = { Point(400, 300), Point(3600, 380), Point(3700, 2700), Point(300, 2650) };
    const real bends[4] = { real(0.05), real(0.02), real(0.04), real(-0.02) };
    int dstw = 0, dsth = 0;
    bentQuadOutputSize(quad, bends, NULL, 2200, &dstw, &dsth);
    std::vector<unsigned int> dest(size_t(dstw)*dsth);
    ThreadPool pool(0);
    auto started = std::chrono::steady_clock::now();
    warpQuadRGBA(source.data(), srcw, srch, dest.data(), dstw, dsth, quad, &pool);
    auto homographyDone = std::chrono::steady_clock::now();
    warpBentQuadRGBA(source.data(), srcw, srch, dest.data(), dstw, dsth, quad, bends, NULL, 0, &pool);
    auto bentDone = std::chrono::steady_clock::now();
    warpBentQuadRGBA(source.data(), srcw, srch, dest.data(), dstw, dsth, quad, bends, NULL, 0, NULL);
    auto singleDone = std::chrono::steady_clock::now();
    auto ms = [](std::chrono::steady_clock::duration span) {
      return (long)std::chrono::duration_cast<std::chrono::milliseconds>(span).count(); };
    printf("12 MP -> %dx%d: homography %ld ms, curved %ld ms (threaded), curved %ld ms single-threaded\n",
        dstw, dsth, ms(homographyDone - started), ms(bentDone - homographyDone), ms(singleDone - bentDone));
  }
#endif
}

int runScanTests()
{
  nChecksFailed = 0;
  testHomography();
  testWarp();
  testBentWarp();
  testOutputSize();
  testFlattenIllumination();
  testWhitenAndSharpen();
  testBinarize();
  testRotate();
  testEnhanceDocument();
  testQuadDetect();
  testQuadDetectRealistic();
  testQuadDetectPrecision();
  return nChecksFailed;
}

#ifdef SCANTEST_MAIN
int main()
{
  int nFailed = runScanTests();
  printf(nFailed ? "scantest: %d checks FAILED\n" : "scantest: all checks passed\n", nFailed);
  return nFailed ? 1 : 0;
}
#endif
