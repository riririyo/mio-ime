// Copyright 2026 sakiyomi contributors. Same license as the rest of Mozc
// (BSD 3-Clause, see the LICENSE file).
//
// sakiyomi: renders the taskbar input-mode marks (new blue badge and the old
// adaptive text marks) onto dark and light backgrounds and writes PNGs, so
// that CI can show how they look. Used by
// .github/workflows/sakiyomi-icon-preview.yaml only; not shipped.
//
// Usage: text_icon_preview.exe <output directory>

#include <wil/resource.h>
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "base/win32/wide_char.h"
#include "win32/base/text_icon.h"

namespace {

using ::mozc::win32::TextIcon;

constexpr char kFont[] = "ＭＳ ゴシック";
constexpr int kSizes[] = {16, 20, 24, 32};
constexpr int kCell = 40;

struct Mark {
  const char* text;
  bool shield;
};
// Rows, top to bottom.
constexpr Mark kMarks[] = {
    {"あ", false}, {"A", false},  {"ア", false}, {"Ａ", false},
    {"_A", false}, {"_ｱ", false}, {"あ", true},  {"A", true},
};

uint32_t Crc32(const uint8_t* data, size_t len, uint32_t crc = 0) {
  static uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
      table[n] = c;
    }
    init = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
  return ~crc;
}

void PutU32(std::vector<uint8_t>* out, uint32_t v) {
  out->push_back(v >> 24);
  out->push_back((v >> 16) & 0xff);
  out->push_back((v >> 8) & 0xff);
  out->push_back(v & 0xff);
}

void Chunk(std::vector<uint8_t>* out, const char* type,
           const std::vector<uint8_t>& data) {
  PutU32(out, static_cast<uint32_t>(data.size()));
  std::vector<uint8_t> body(type, type + 4);
  body.insert(body.end(), data.begin(), data.end());
  out->insert(out->end(), body.begin(), body.end());
  PutU32(out, Crc32(body.data(), body.size()));
}

// |rgb|: width * height * 3 bytes, top-down.
bool WritePng(const std::string& path, int width, int height,
              const std::vector<uint8_t>& rgb) {
  std::vector<uint8_t> raw;
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);
    raw.insert(raw.end(), rgb.begin() + static_cast<size_t>(y) * width * 3,
               rgb.begin() + static_cast<size_t>(y + 1) * width * 3);
  }
  // zlib stream with stored (uncompressed) deflate blocks.
  std::vector<uint8_t> z = {0x78, 0x01};
  size_t pos = 0;
  do {
    const size_t n = std::min<size_t>(65535, raw.size() - pos);
    const bool last = pos + n == raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(n & 0xff);
    z.push_back(n >> 8);
    z.push_back(~n & 0xff);
    z.push_back((~n >> 8) & 0xff);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
  } while (pos < raw.size());
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  PutU32(&z, (b << 16) | a);

  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
  std::vector<uint8_t> ihdr;
  PutU32(&ihdr, width);
  PutU32(&ihdr, height);
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  Chunk(&png, "IHDR", ihdr);
  Chunk(&png, "IDAT", z);
  Chunk(&png, "IEND", {});
  FILE* f = nullptr;
  if (fopen_s(&f, path.c_str(), "wb") != 0 || f == nullptr) return false;
  fwrite(png.data(), 1, png.size(), f);
  fclose(f);
  std::printf("wrote %s (%dx%d)\n", path.c_str(), width, height);
  return true;
}

// A 32-bit top-down DIB section selected into a memory DC.
struct Canvas {
  Canvas(int w, int h) : width(w), height(h) {
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dib.reset(::CreateDIBSection(nullptr, &info, DIB_RGB_COLORS,
                                 reinterpret_cast<void**>(&bits), nullptr, 0));
    dc.reset(::CreateCompatibleDC(nullptr));
    old = ::SelectObject(dc.get(), dib.get());
  }
  ~Canvas() { ::SelectObject(dc.get(), old); }
  void Fill(COLORREF c) {
    for (int i = 0; i < width * height; ++i) {
      bits[i * 4 + 0] = GetBValue(c);
      bits[i * 4 + 1] = GetGValue(c);
      bits[i * 4 + 2] = GetRValue(c);
      bits[i * 4 + 3] = 0xff;
    }
  }
  std::vector<uint8_t> Rgb(int zoom) const {
    std::vector<uint8_t> out(static_cast<size_t>(width) * zoom * height * zoom * 3);
    for (int y = 0; y < height * zoom; ++y) {
      for (int x = 0; x < width * zoom; ++x) {
        const uint8_t* p = bits + (static_cast<size_t>(y / zoom) * width + x / zoom) * 4;
        uint8_t* q = out.data() + (static_cast<size_t>(y) * width * zoom + x) * 3;
        q[0] = p[2];
        q[1] = p[1];
        q[2] = p[0];
      }
    }
    return out;
  }
  int width, height;
  uint8_t* bits = nullptr;
  wil::unique_hbitmap dib;
  wil::unique_hdc dc;
  HGDIOBJ old = nullptr;
};

HICON MakeIcon(bool badge, const Mark& mark, int size, COLORREF old_fg) {
  if (badge) {
    return mark.shield
               ? TextIcon::CreateBadgeIconWithPrivacyShield(size, size,
                                                            mark.text, kFont)
               : TextIcon::CreateBadgeIcon(size, size, mark.text, kFont);
  }
  return mark.shield ? TextIcon::CreateAdaptiveIconWithPrivacyShield(
                           size, size, mark.text, kFont, old_fg)
                     : TextIcon::CreateAdaptiveIcon(size, size, mark.text,
                                                    kFont, old_fg);
}

// Draws one group (new badge or old marks) on |bg|. Columns: 16, 20, 24, 32.
bool DrawGroup(Canvas* canvas, bool badge, COLORREF bg, COLORREF old_fg) {
  canvas->Fill(bg);
  int row = 0;
  for (const Mark& mark : kMarks) {
    int col = 0;
    for (int size : kSizes) {
      wil::unique_hicon icon(MakeIcon(badge, mark, size, old_fg));
      if (!icon) {
        std::printf("FAILED to create icon: badge=%d row=%d size=%d\n", badge,
                    row, size);
        return false;
      }
      const int x = col * kCell + (kCell - size) / 2;
      const int y = row * kCell + (kCell - size) / 2;
      ::DrawIconEx(canvas->dc.get(), x, y, icon.get(), size, size, 0, nullptr,
                   DI_NORMAL);
      ++col;
    }
    ++row;
  }
  ::GdiFlush();
  return true;
}

// How DrawIconEx treats a 32-bit icon pixel B=G=R=255, A=128 on black:
// about 128 = straight alpha (the system premultiplies), about 255 = the
// bits are taken as premultiplied.
void AlphaProbe() {
  constexpr int kSize = 4;
  Canvas src(kSize, kSize);
  for (int i = 0; i < kSize * kSize; ++i) {
    src.bits[i * 4 + 0] = src.bits[i * 4 + 1] = src.bits[i * 4 + 2] = 0xff;
    src.bits[i * 4 + 3] = 128;
  }
  std::vector<uint8_t> mask_bits(2 * kSize, 0);
  wil::unique_hbitmap mask(::CreateBitmap(kSize, kSize, 1, 1, mask_bits.data()));
  ICONINFO info = {};
  info.fIcon = TRUE;
  info.hbmColor = src.dib.get();
  info.hbmMask = mask.get();
  ::GdiFlush();
  ::SelectObject(src.dc.get(), src.old);  // CreateIconIndirect copies the bits.
  wil::unique_hicon icon(::CreateIconIndirect(&info));
  Canvas dst(kSize, kSize);
  dst.Fill(RGB(0, 0, 0));
  ::DrawIconEx(dst.dc.get(), 0, 0, icon.get(), kSize, kSize, 0, nullptr,
               DI_NORMAL);
  ::GdiFlush();
  std::printf("alpha probe: icon=%d drawn RGB=(%d,%d,%d) (128=straight alpha, "
              "255=premultiplied)\n",
              icon ? 1 : 0, dst.bits[6], dst.bits[5], dst.bits[4]);
}

void FontProbe() {
  LOGFONT logfont = {};
  logfont.lfHeight = -12;
  logfont.lfCharSet = DEFAULT_CHARSET;
  const std::wstring name = mozc::win32::Utf8ToWide(kFont);
  wcscpy_s(logfont.lfFaceName, name.c_str());
  wil::unique_hfont font(::CreateFontIndirect(&logfont));
  wil::unique_hdc dc(::CreateCompatibleDC(nullptr));
  HGDIOBJ old = ::SelectObject(dc.get(), font.get());
  wchar_t face[LF_FACESIZE] = {};
  ::GetTextFaceW(dc.get(), LF_FACESIZE, face);
  ::SelectObject(dc.get(), old);
  std::printf("font probe: requested MS Gothic, got \"%s\" (%s)\n",
              mozc::win32::WideToUtf8(face).c_str(),
              name == face ? "match" : "SUBSTITUTED");
}

// Numbers about each new mark (the MS Gothic used on Windows): the badge
// box, the box of the text/shield pixels (lighter than the badge), how far it
// is from the badge edge, and how many pixels are pure white.
void PrintBadgeStats() {
  const int badge_r = GetRValue(TextIcon::kBadgeColor);
  for (const Mark& mark : kMarks) {
    for (int size : kSizes) {
      wil::unique_hicon icon(MakeIcon(true, mark, size, 0));
      ICONINFO info = {};
      if (!icon || !::GetIconInfo(icon.get(), &info)) {
        std::printf("STAT FAILED\n");
        continue;
      }
      wil::unique_hbitmap color(info.hbmColor);
      wil::unique_hbitmap mask(info.hbmMask);
      BITMAPINFO bmi = {};
      bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
      bmi.bmiHeader.biWidth = size;
      bmi.bmiHeader.biHeight = -size;
      bmi.bmiHeader.biPlanes = 1;
      bmi.bmiHeader.biBitCount = 32;
      bmi.bmiHeader.biCompression = BI_RGB;
      std::vector<RGBQUAD> px(static_cast<size_t>(size) * size);
      wil::unique_hdc dc(::CreateCompatibleDC(nullptr));
      ::GetDIBits(dc.get(), color.get(), 0, size, px.data(), &bmi,
                  DIB_RGB_COLORS);
      int bx0 = size, by0 = size, bx1 = -1, by1 = -1;
      int ix0 = size, iy0 = size, ix1 = -1, iy1 = -1;
      int white = 0, light_on_edge = 0, partial_alpha = 0;
      for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
          const RGBQUAD& p = px[static_cast<size_t>(y) * size + x];
          if (p.rgbReserved > 0) {
            bx0 = std::min(bx0, x); bx1 = std::max(bx1, x);
            by0 = std::min(by0, y); by1 = std::max(by1, y);
          }
          if (p.rgbReserved > 0 && p.rgbReserved < 255) ++partial_alpha;
          if (p.rgbRed > badge_r + 40) {
            ix0 = std::min(ix0, x); ix1 = std::max(ix1, x);
            iy0 = std::min(iy0, y); iy1 = std::max(iy1, y);
            if (p.rgbReserved < 255) ++light_on_edge;
          }
          if (p.rgbReserved == 255 && p.rgbRed == 255 && p.rgbGreen == 255 &&
              p.rgbBlue == 255) {
            ++white;
          }
        }
      }
      const int margin = std::min({ix0 - bx0, iy0 - by0, bx1 - ix1, by1 - iy1});
      std::printf("STAT %s%s size=%d badge=(%d,%d)-(%d,%d) ink=(%d,%d)-(%d,%d) "
                  "ink_size=%dx%d margin=%d white_px=%d light_px_on_edge=%d "
                  "edge_alpha_px=%d\n",
                  mark.text, mark.shield ? "+shield" : "", size, bx0, by0, bx1,
                  by1, ix0, iy0, ix1, iy1, ix1 - ix0 + 1, iy1 - iy0 + 1,
                  margin, white, light_on_edge, partial_alpha);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: %s <output dir>\n", argv[0]);
    return 2;
  }
  const std::string dir = argv[1];
  FontProbe();
  AlphaProbe();
  PrintBadgeStats();

  struct Background {
    const char* name;
    COLORREF bg;
    COLORREF old_fg;  // the old mark's color (taskbar text color)
  };
  constexpr Background kBackgrounds[] = {
      {"dark", RGB(32, 32, 32), RGB(0xff, 0xff, 0xff)},
      {"light", RGB(238, 238, 238), RGB(0, 0, 0)},
  };
  const int width = kCell * static_cast<int>(std::size(kSizes));
  const int height = kCell * static_cast<int>(std::size(kMarks));

  // Actual size: new dark | new light | old dark | old light.
  Canvas all(width * 4, height);
  int panel = 0;
  bool ok = true;
  for (bool badge : {true, false}) {
    for (const Background& bg : kBackgrounds) {
      Canvas group(width, height);
      ok = DrawGroup(&group, badge, bg.bg, bg.old_fg) && ok;
      const std::string name =
          std::string(badge ? "new" : "old") + "_" + bg.name;
      ok = WritePng(dir + "\\" + name + "_x4.png", width * 4, height * 4,
                    group.Rgb(4)) && ok;
      ::BitBlt(all.dc.get(), panel * width, 0, width, height, group.dc.get(),
               0, 0, SRCCOPY);
      ++panel;
    }
  }
  ::GdiFlush();
  ok = WritePng(dir + "\\all_1x.png", all.width, all.height, all.Rgb(1)) && ok;
  ok = WritePng(dir + "\\all_x2.png", all.width * 2, all.height * 2,
                all.Rgb(2)) && ok;
  return ok ? 0 : 1;
}
