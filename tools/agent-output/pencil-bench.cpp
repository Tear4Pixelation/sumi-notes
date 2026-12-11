// Synthetic light-pencil photo for tuning the mono filter (not part of the repo build).
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <vector>
#include <random>
#include <chrono>
#include "ulib/imageenhance.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

int main(int argc, char** argv)
{
  const int width = 1200, height = 1600, nRows = 24;
  std::mt19937 rng(7);
  std::normal_distribution<float> gauss(0, 1);
  std::vector<float> coverage(width*height, 0.f);
  std::vector<unsigned char> truth(width*height, 0), rowClass(width*height, 0);
  std::vector<float> peakMap(width*height, 0.f);
  const float peakDarkness[4] = {45, 70, 100, 230};
  auto stroke = [&](float x0, float y0, float x1, float y1, float strokeWidth, int strengthClass) {
    int steps = int(hypotf(x1 - x0, y1 - y0))*2;
    for(int step = 0; step <= steps; ++step) {
      float t = step/float(steps), x = x0 + (x1 - x0)*t, y = y0 + (y1 - y0)*t + 4*sinf(t*40);
      for(int dy = -4; dy <= 4; ++dy) for(int dx = -4; dx <= 4; ++dx) {
        float distance = hypotf(float(dx), float(dy));
        float value = std::max(0.f, std::min(1.f, strokeWidth/2 + 0.5f - distance));
        int px = int(x) + dx, py = int(y) + dy;
        if(px < 0 || py < 0 || px >= width || py >= height) continue;
        size_t index = size_t(py)*width + px;
        if(value > coverage[index]) { coverage[index] = value; peakMap[index] = peakDarkness[strengthClass]; if(value > 0.5f) { truth[index] = 1; rowClass[index] = strengthClass + 1; } }
      }
    }
  };
  // rows cycle through peak darkness 45, 70, 100 (pencil, lightest first) and 230 (black pen)
  for(int row = 0; row < nRows; ++row) {
    int strengthClass = row % 4;
    float y = 80 + row*60;
    for(int seg = 0; seg < 10; ++seg) {
      float x = 60 + seg*110;
      stroke(x, y, x + 80, y + (seg % 2 ? 10 : -10), strengthClass == 3 ? 3.f : 2.2f, strengthClass);
      if(strengthClass < 2 && seg % 2 == 0) stroke(x, y - 16, x + 80, y - 16, 3.f, 3);  // black pen just above the pencil
    }
  }
  std::vector<unsigned int> page(width*height);
  std::vector<float> grain(width*height);
  for(auto& value : grain) value = gauss(rng);
  for(int y = 0; y < height; ++y) for(int x = 0; x < width; ++x) {
    size_t index = size_t(y)*width + x;
    // paper: brightness falloff + a hard shadow corner + texture blotches + sensor noise
    float light = 235 - 40*x/float(width) + (x > 700 && y < 700 ? -25 : 0);
    float blotch = 4*sinf(x*0.045f)*sinf(y*0.037f) + 3*sinf(x*0.2f + y*0.13f);
    float darkness = coverage[index]*peakMap[index];
    float value = (light + blotch + 3.5f*grain[index])*(1 - darkness/255.f);
    unsigned char byte = (unsigned char)std::max(0.f, std::min(255.f, value));
    unsigned int red = byte, green = (unsigned int)(byte*0.97f), blue = (unsigned int)(byte*0.9f);
    page[index] = 0xFF000000u | (blue << 16) | (green << 8) | red;
  }
  { // 3x3 box blur, like a lens
    std::vector<unsigned int> blurred = page;
    for(int y = 1; y < height - 1; ++y) for(int x = 1; x < width - 1; ++x) for(int channel = 0; channel < 3; ++channel) {
      int sum = 0;
      for(int dy = -1; dy <= 1; ++dy) for(int dx = -1; dx <= 1; ++dx)
        sum += ((unsigned char*)&page[(y + dy)*width + x + dx])[channel];
      ((unsigned char*)&blurred[y*width + x])[channel] = (unsigned char)(sum/9);
    }
    page = blurred;
  }
  stbi_write_png("src.png", width, height, 4, page.data(), width*4);
  std::vector<unsigned int> mono = page;
  double bestMs = 1e9;
  for(int run = 0; run < 3; ++run) {
    mono = page;
    auto start = std::chrono::steady_clock::now();
    enhanceDocument(mono.data(), width, height, SCAN_MONO);
    bestMs = std::min(bestMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }
  stbi_write_png(argc > 1 ? argv[1] : "mono.png", width, height, 4, mono.data(), width*4);
  std::vector<unsigned char> nearInk(width*height, 0);
  for(int y = 0; y < height; ++y) for(int x = 0; x < width; ++x) if(truth[y*width + x])
    for(int dy = -6; dy <= 6; ++dy) for(int dx = -6; dx <= 6; ++dx) {
      int px = x + dx, py = y + dy;
      if(px >= 0 && py >= 0 && px < width && py < height) nearInk[py*width + px] = 1;
    }
  long hits[5] = {0}, totals[5] = {0}, paperBlack = 0, paperTotal = 0;
  for(int index = 0; index < width*height; ++index) {
    bool black = ((unsigned char*)&mono[index])[0] == 0;
    if(truth[index]) { totals[rowClass[index]]++; hits[rowClass[index]] += black; }
    else if(!nearInk[index]) { paperTotal++; paperBlack += black; }
  }
  printf("recall peak45 %.2f  peak70 %.2f  peak100 %.2f  pen %.2f | paper speckle %.4f%% | %.0f ms\n",
      hits[1]/double(totals[1]), hits[2]/double(totals[2]), hits[3]/double(totals[3]), hits[4]/double(totals[4]),
      100.0*paperBlack/paperTotal, bestMs);
  return 0;
}
