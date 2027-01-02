// A countdown's figure, written on the stand-in as the toolkit writes it in the window (its
// linux/text_linux.c and shaders): the desktop's monospace font, lightly hinted, each character on
// the nearest quarter of a pixel, its coverage bent as the toolkit bends it for text on black.
#include "linux.h"

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include <math.h>
#include <stdlib.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H

#define FIGURE_MAX 16 // characters: more than any countdown has

// Both are held only while a stand-in writes a figure.
static FT_Library library;
static FT_Face face;

static bool open_face(void) {
    if (face) return true;
    if (!library && FT_Init_FreeType(&library) != 0) return false;
    FcPattern *wanted = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, (const FcChar8 *)"monospace", FC_WEIGHT,
                                       FcTypeInteger, FC_WEIGHT_REGULAR, (char *)NULL);
    if (!wanted) return false;
    FcConfigSubstitute(NULL, wanted, FcMatchPattern);
    FcDefaultSubstitute(wanted);
    FcResult result = FcResultNoMatch;
    FcPattern *found = FcFontMatch(NULL, wanted, &result);
    FcChar8 *path = NULL;
    int index = 0;
    if (found && result == FcResultMatch && FcPatternGetString(found, FC_FILE, 0, &path) == FcResultMatch) {
        FcPatternGetInteger(found, FC_INDEX, 0, &index);
        if (FT_New_Face(library, (const char *)path, index, &face) != 0) face = NULL;
    }
    if (found) FcPatternDestroy(found);
    FcPatternDestroy(wanted);
    return face != NULL;
}

void sona_figures_forget(void) {
    if (face) FT_Done_Face(face);
    if (library) FT_Done_FreeType(library);
    face = NULL;
    library = NULL;
}

// ---- Coverage, as the toolkit's glyph shader has it ----

static float to_linear(float c) { return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }

static float to_srgb(float l) { return l <= 0.0031308f ? l * 12.92f : 1.055f * powf(l, 1.0f / 2.4f) - 0.055f; }

// The coverage that blends to what `a` would give in sRGB, were the backdrop `under`.
static float bent(float a, float ink, float under) {
    float ink_linear = to_linear(ink), under_linear = to_linear(under), range = ink_linear - under_linear;
    if (fabsf(range) < 0.02f) return a;
    float aim = to_linear(under + a * (ink - under));
    return fminf(fmaxf((aim - under_linear) / range, 0.0f), 1.0f);
}

// The gray of a pixel that ink of `shade` covers this much, on black.
static uint8_t inked(uint8_t coverage, uint8_t shade) {
    float a = coverage / 255.0f, ink = shade / 255.0f;
    if (a <= 0.002f) return 0;
    // Bright ink is bent as for a dark backdrop, dim ink as for a light one, with a blend between.
    float t = fminf(fmaxf((ink - 0.35f) / 0.3f, 0.0f), 1.0f);
    t = t * t * (3.0f - 2.0f * t);
    float boosted = bent(a, ink, 0.94f) * (1.0f - t) + bent(a, ink, 0.06f) * t;
    if (boosted <= 0.002f) return 0;
    return (uint8_t)lroundf(to_srgb(to_linear(ink) * boosted) * 255.0f);
}

// ---- The figure ----

// Adds the glyph of `c`, its pen at `pen` on the baseline, to the coverage.
static void stamp(uint8_t c, float pen, int baseline, uint8_t *coverage, int left, int top, int w, int h) {
    float whole = floorf(pen);
    FT_Vector shift = { (FT_Pos)((unsigned)floorf((pen - whole) * 4.0f) & 3u) * 16, 0 };
    FT_Set_Transform(face, NULL, &shift);
    FT_Error error = FT_Load_Char(face, c, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT);
    if (!error) error = FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL);
    FT_Set_Transform(face, NULL, NULL);
    const FT_Bitmap *ink = &face->glyph->bitmap;
    if (error || ink->pixel_mode != FT_PIXEL_MODE_GRAY || ink->pitch < 0) return;
    int x0 = (int)whole + face->glyph->bitmap_left - left, y0 = baseline - face->glyph->bitmap_top - top;
    for (int row = 0; row < (int)ink->rows; row++) {
        for (int column = 0; column < (int)ink->width; column++) {
            int x = x0 + column, y = y0 + row;
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            uint8_t value = ink->buffer[row * ink->pitch + column];
            if (value > coverage[y * w + x]) coverage[y * w + x] = value;
        }
    }
}

void sona_standin_figures(const uint8_t *text, size_t len, float right, float middle, float size, uint8_t shade) {
    if (!sona_standin_up() || len == 0 || len > FIGURE_MAX || !open_face()) return;
    float scale = sona_x.scale;
    // The size in quarter pixels, as the toolkit rounds it.
    long quarters = lroundf(fmaxf(size, 6.0f) * scale * 4.0f);
    if (FT_Set_Char_Size(face, 0, quarters * 16, 72, 72) != 0) return;
    float advances[FIGURE_MAX], width = 0.0f;
    for (size_t i = 0; i < len; i++) {
        FT_Fixed advance = 0;
        FT_Get_Advance(face, FT_Get_Char_Index(face, text[i]), FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING, &advance);
        advances[i] = (float)((advance + (1 << 9)) >> 10) / 64.0f; // 16.16 to 26.6, as HarfBuzz does
        width += advances[i];
    }
    float ascent = (float)face->size->metrics.ascender / 64.0f;
    float descent = (float)-face->size->metrics.descender / 64.0f;
    float pen = right * scale - width; // the figure ends at `right`, centred on `middle`
    int baseline = (int)lroundf(middle * scale + (ascent - descent) * 0.5f);
    int left = (int)floorf(pen) - 1, top = baseline - (int)ceilf(ascent);
    int w = (int)ceilf(right * scale) + 1 - left, h = (int)ceilf(ascent) + (int)ceilf(descent);
    if (left < 0 || top < 0 || w <= 0 || h <= 0) return;
    size_t count = (size_t)w * (size_t)h;
    uint8_t *coverage = calloc(count, 1), *picture = malloc(count * 4);
    if (coverage && picture) {
        for (size_t i = 0; i < len; i++) {
            stamp(text[i], pen, baseline, coverage, left, top, w, h);
            pen += advances[i];
        }
        for (size_t i = 0; i < count; i++) {
            uint8_t gray = inked(coverage[i], shade);
            uint8_t *pixel = picture + 4 * i;
            pixel[0] = pixel[1] = pixel[2] = gray;
            pixel[3] = 255;
        }
        sona_standin_paint((uint32_t)left, (uint32_t)top, (uint32_t)w, (uint32_t)h, picture, count * 4);
    }
    free(coverage);
    free(picture);
}
