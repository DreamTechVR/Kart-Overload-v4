#include <kamek.hpp>
#include <Race/Racers/Engine.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRaceRankNum.hpp>
#include <core/egg/DVD/DvdRipper.hpp>
#include <core/rvl/OS/OSCache.hpp>
#include <core/rvl/tpl.hpp>

//MKWRO: the big place number of a race goes up to 100th. The game only has finished pictures of 1st to 12th; the digits and
//endings cut from those are in Assets/PlaceFont.bin (made by V:/MKWRO tools/racers/ui/pack_font.py). From 13th on the number
//is drawn into a picture of our own, which the control shows in place of the 12th one. One player only: the small numbers of
//split screen stay at 12th
extern "C" void mkwroRankNumLoad(CtrlRaceRankNum* num, const char* variant, u8 hudSlotId); //807f4bb4

namespace Pulsar {
namespace Racers {

struct FontGlyph {
    u8 width, height;
    u8 left;    //from the picture's edge to the digit's face
    u8 face;    //width of the face
    u8 top;
    u8 padding[3];
    u32 offset; //pixels, one byte each
};
struct PlaceFont {
    static const u32 MAGIC = 'MKPF';
    u32 magic;
    u16 count;
    u16 padding;
    FontGlyph glyphs[1]; //0 to 9, 100, th, st, nd, rd, French, German, Spanish, Italian; then the 256 colours
};
enum {
    GLYPH_100 = 10, GLYPH_TH, GLYPH_ST, GLYPH_ND, GLYPH_RD, GLYPH_COUNT = 19,
    WIDTH = 180, HEIGHT = 128, IMAGE_SIZE = WIDTH * HEIGHT * 2, FORMAT_RGB5A3 = 5
};
struct Language {
    const char* texture;
    u8 ending; //GLYPH_TH: English, chosen by the number
    u8 start;
    s8 gap;
};
static const Language languages[] = {
    { "fm_position_no_st_64x64_f_12.tpl", 15, 11, 14 },
    { "fm_position_no_st_64x64_g_12.tpl", 16, 26, -11 },
    { "fm_position_no_st_64x64_s_12.tpl", 17, 11, 12 },
    { "fm_position_no_st_64x64_i_12.tpl", 18, 14, 14 },
    { "tt_position_no_st_64x64_12.tpl", GLYPH_TH, 11, -2 } //last: some languages have an English picture too
};

static CtrlRaceRankNum* control = nullptr; //set while everything below is there
static const Language* language;
static const PlaceFont* font;
static u16* images[2]; //in turns: the graphics chip may still be reading the last one
static u32 curImage;
static TPLHeader* header;
static void* image12th;

static void Prepare(CtrlRaceRankNum* num) {
    TPLPalettePtr tpl = nullptr;
    for(u32 i = 0; i < sizeof(languages) / sizeof(Language) && tpl == nullptr; ++i) {
        language = &languages[i];
        tpl = static_cast<TPLPalettePtr>(num->layout.resources->multiArcResourceAccessor.GetResource(nw4r::lyt::res::RESOURCETYPE_TEXTURE, language->texture));
    }
    if(tpl == nullptr) return;
    if(reinterpret_cast<u32>(tpl->descriptorArray) < 0x80000000) TPLBind(tpl);
    header = tpl->descriptorArray[0].textureHeader;
    if(header->width != WIDTH || header->height != HEIGHT || header->format != FORMAT_RGB5A3) return; //someone's own pictures
    image12th = header->data;
    if(image12th < tpl || image12th > tpl + 0x100) image12th = reinterpret_cast<u8*>(tpl) + 0x40; //still one of ours

    //no heap given: the one the controls are made in, which goes away with them
    font = static_cast<const PlaceFont*>(EGG::DvdRipper::LoadToMainRAM("PlaceFont.bin", nullptr, nullptr, EGG::DvdRipper::ALLOC_FROM_HEAD, 0, nullptr, nullptr));
    if(font == nullptr || font->magic != PlaceFont::MAGIC || font->count != GLYPH_COUNT) return;
    images[0] = static_cast<u16*>(EGG::Heap::alloc(IMAGE_SIZE * 2, 0x20));
    if(images[0] == nullptr) return;
    images[1] = images[0] + WIDTH * HEIGHT;
    control = num;
}

static void LoadControl(CtrlRaceRankNum* num, const char* variant, u8 hudSlotId) {
    mkwroRankNumLoad(num, variant, hudSlotId);
    const RacedataScenario& scenario = Racedata::sInstance->racesScenario;
    if(hudSlotId != 0) return;
    control = nullptr;
    if(scenario.playerCount > INLINE_RACERS && scenario.localPlayerCount == 1) Prepare(num);
}
kmCall(0x80857dec, LoadControl);

static u32 Channel4(u32 color, u32 shift) { return color >> shift & 0xF; }

static bool IsBright(u32 color) {
    return Channel4(color, 8) >= 6 || Channel4(color, 4) >= 6 || Channel4(color, 0) >= 6;
}

//A soft dark edge on top of what is there
static u16 Blend(u32 over, u32 under) {
    const u32 alpha = over >> 12;
    if(under & 0x8000) {
        u32 result = 0x8000;
        for(u32 i = 0; i < 3; ++i) {
            const u32 mixed = (Channel4(over, i * 4) * 2 * alpha + (under >> i * 5 & 0x1F) * (7 - alpha)) / 7;
            result |= mixed << i * 5;
        }
        return result;
    }
    return alpha >= under >> 12 ? over : under;
}

static void DrawGlyph(u16* image, u32 id, s32 x) {
    const FontGlyph& glyph = font->glyphs[id];
    const u16* colors = reinterpret_cast<const u16*>(&font->glyphs[GLYPH_COUNT]);
    const u8* pixel = reinterpret_cast<const u8*>(font) + glyph.offset;
    x -= glyph.left;
    for(s32 row = glyph.top; row < glyph.top + glyph.height; ++row) {
        for(s32 column = x; column < x + glyph.width; ++column, ++pixel) {
            const u32 color = colors[*pixel];
            if(color == 0 || row >= HEIGHT || column < 0 || column >= WIDTH) continue;
            //4x4 blocks
            u16& target = image[(row & ~3) * WIDTH + (column & ~3) * 4 + (row & 3) * 4 + (column & 3)];
            //the digits' faces are a little see-through, but must not show the shadow of the digit before
            if(color & 0x8000 || IsBright(color)) target = color;
            else target = Blend(color, target);
        }
    }
}

static void DrawPlace(u16* image, u32 place) {
    memset(image, 0, IMAGE_SIZE);
    s32 x = language->start;
    u32 digits[2] ={ place / 10, place % 10 };
    u32 count = 2;
    if(place >= 100) {
        digits[0] = GLYPH_100;
        count = 1;
    }
    for(u32 i = 0; i < count; ++i) {
        DrawGlyph(image, digits[i], x);
        x += font->glyphs[digits[i]].face - 3;
    }
    u32 ending = language->ending;
    const u32 last = place % 10;
    if(ending == GLYPH_TH && last >= 1 && last <= 3 && place / 10 % 10 != 1) ending = GLYPH_TH + last;
    DrawGlyph(image, ending, x + 3 + language->gap);
    OS::DCFlushRange(image, IMAGE_SIZE);
}

static void SetPlace(AnimationGroup& group, u32 id, float frame) {
    register CtrlRaceRankNum* num;
    asm(mr num, r30;);
    const s32 place = static_cast<s32>(frame) + 1;
    if(place >= INLINE_RACERS) {
        if(num == control) {
            if(place > INLINE_RACERS) {
                curImage ^= 1;
                DrawPlace(images[curImage], place > 100 ? 100 : place);
                header->data = images[curImage];
            }
            else header->data = image12th;
            OS::DCFlushRange(header, sizeof(TPLHeader));
        }
        frame = static_cast<float>(INLINE_RACERS - 1);
    }
    group.PlayAnimationAtFrameAndDisable(id, frame);
}
kmCall(0x807f496c, SetPlace);
kmCall(0x807f4b5c, SetPlace);

}//namespace Racers
}//namespace Pulsar
