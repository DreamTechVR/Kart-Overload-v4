#include <kamek.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <Race/NewItems/ItemTables.hpp>
#include <Race/NewItems/ItemToggles.hpp>
#include <PulsarSystem.hpp>

//Gives the game room for more than 19 item IDs without replacing any vanilla item.
//The game's own tables stay untouched: every place that reads them is pointed at bigger copies here,
//and every size, stride or count that depends on the number of items is raised to ITEM_COUNT.
//All addresses are PAL; Kamek ports them to the other regions.

namespace Pulsar {
namespace NewItems {

enum {
    ROW = ITEM_COUNT * 2,           //one odds column: a u16 per item
    ROULETTE = 4 + ITEM_COUNT * 4   //per-player roulette block
};

static Item::Behavior behaviours[ITEM_COUNT];
static u16 decideSums[ITEM_COUNT];

Item::Behavior& GetBehavior(ItemId id) { return behaviours[id]; }

//Item::Manager's constructor refills the behaviour table every race (0x807bcae0). Let it, then copy.
static void FillBehaviours() {
    Item::InitAllBehavior();
    memcpy(behaviours, Item::Behavior::behaviourTable, sizeof(Item::Behavior) * VANILLA_ITEM_COUNT);
    memset(&behaviours[VANILLA_ITEM_COUNT], 0, sizeof(Item::Behavior) * (ITEM_COUNT - VANILLA_ITEM_COUNT));
    //Placeholder until it has its own object: Bowser's Shell behaves like a green shell
    behaviours[BOWSER_SHELL] = behaviours[GREEN_SHELL];
    ResetBowserShell();
}
kmCall(0x80799338, FillBehaviours);

//Every "lis rX, 0x809c; addi rX, rX, 0x36a0" that builds the table's address: the addi is replaced with a
//branch to a stub that loads our table into the same register. The lis is left alone.
#define TABLE_SITE(name, addr, reg) \
    asmFunc name() { ASM(nofralloc; lis reg, behaviours@ha; addi reg, reg, behaviours@l; blr;) } \
    kmBranch(addr, name); \
    kmPatchExitPoint(name, addr + 4);

TABLE_SITE(TableOnlineSums,     0x8065e0d8, r31)
TABLE_SITE(TableOnlineArrays,   0x8065f788, r22)
TABLE_SITE(TableCPU,            0x80733c44, r3)
TABLE_SITE(TableBreakable,      0x8076ef60, r4)
TABLE_SITE(TableCapacities,     0x80790fdc, r5)
TABLE_SITE(TableUse,            0x80791964, r3)
TABLE_SITE(TableUseType,        0x80798274, r3)
TABLE_SITE(TableCount1,         0x80798f24, r5)
TABLE_SITE(TableCount2,         0x80798f5c, r3)
TABLE_SITE(TableCanSpawn,       0x80799b40, r4)
TABLE_SITE(TableSpawnLimits,    0x80799c10, r4)
TABLE_SITE(TableProcessOdds,    0x807baa44, r23)
TABLE_SITE(TableDrop1,          0x807bc400, r4)
TABLE_SITE(TableDrop2,          0x807bc468, r8)
TABLE_SITE(TableInventory1,     0x807bc7c4, r3)
TABLE_SITE(TableInventory2,     0x807bc89c, r3)
TABLE_SITE(TableInventoryInit,  0x807bc918, r7)
TABLE_SITE(TableSetItem,        0x807bc950, r6)

//Roulette decision setup: table in r26, per-item sums in r16 (replaces 0x807bb6b4-0x807bb6c8)
asmFunc DecideSetup() {
    ASM(
        nofralloc;
        lis r26, behaviours@ha;
        addi r26, r26, behaviours@l;
        lis r16, decideSums@ha;
        addi r16, r16, decideSums@l;
        li r21, 0;
        li r17, 0;
        blr;
    )
}
kmBranch(0x807bb6b4, DecideSetup);
kmPatchExitPoint(DecideSetup, 0x807bb6cc);

//Roulette reading the per-item sums back (replaces 0x807bb868-0x807bb870)
asmFunc DecideSums() {
    ASM(
        nofralloc;
        lis r4, decideSums@ha;
        addi r4, r4, decideSums@l;
        clrlwi r3, r3, 16;
        blr;
    )
}
kmBranch(0x807bb868, DecideSums);
kmPatchExitPoint(DecideSums, 0x807bb874);

//The VS odds post-process copies and clears whole columns with unrolled code for 19 u16s.
//These stubs do the remaining items (0x13-0x15) and step by the new column size.
asmFunc CopyColumnTail() {
    ASM(
        nofralloc;
        lhz r0, 0x26(r4);
        sth r0, 0x26(r7);
        lhz r0, 0x28(r4);
        sth r0, 0x28(r7);
        lhz r0, 0x2a(r4);
        sth r0, 0x2a(r7);
        addi r7, r7, 0x2c; //ROW
        blr;
    )
}
kmBranch(0x807badfc, CopyColumnTail);
kmPatchExitPoint(CopyColumnTail, 0x807bae00);

asmFunc ClearColumnTail() {
    ASM(
        nofralloc;
        sth r3, 0x26(r4);
        sth r3, 0x28(r4);
        sth r3, 0x2a(r4);
        addi r4, r4, 0x2c; //ROW
        blr;
    )
}
kmBranch(0x807bae74, ClearColumnTail);
kmPatchExitPoint(ClearColumnTail, 0x807bae78);

//Sizes, strides and counts
kmWrite32(0x807baa20, 0x1C7F0000 | ROW);                    //mulli r3, r31: odds array size
kmWrite32(0x807bacc0, 0x38C60000 | ROW);                    //addi r6, r6
kmWrite32(0x807bacc4, 0x38E70000 | ROULETTE);               //addi r7, r7
kmWrite32(0x807bad5c, 0x1C000000 | ROW);                    //mulli r0, r0
kmWrite32(0x807bae0c, 0x1C890000 | ROW);                    //mulli r4, r9
kmWrite32(0x807baf5c, 0x38600000 | ROULETTE);               //li r3: roulette alloc
kmWrite32(0x807baf80, 0x38600000 | (0x10 + 12 * ROULETTE)); //li r3: roulette array alloc
kmWrite32(0x807baf94, 0x38C00000 | ROULETTE);               //li r6: roulette ctor stride
kmWrite32(0x807bb284, 0x1C7D0000 | ROULETTE);               //mulli r3, r29
kmWrite32(0x807bb2a0, 0x38C00000 | ROULETTE);               //li r6
kmWrite32(0x807bb338, 0x2C0A0000 | ITEM_COUNT);             //cmpwi r10
kmWrite32(0x807bb340, 0x38C60000 | ROW);                    //addi r6, r6
kmWrite32(0x807bb344, 0x38E70000 | ROULETTE);               //addi r7, r7
kmWrite32(0x807bb620, 0x1C640000 | ROW);                    //mulli r3, r4
kmWrite32(0x807bb6a8, 0x3B600000 | ITEM_COUNT);             //li r27: items the roulette considers
kmWrite32(0x807bb8f8, 0x1C000000 | ROULETTE);               //mulli r0, r0
kmWrite32(0x807bb954, 0x1C000000 | ROULETTE);               //mulli r0, r0

//The odds arrays are filled from the odds file; zero them first so items a file doesn't list stay at 0%
static void* NewZeroed(u32 size) {
    void* ret = new u8[size];
    if(ret != nullptr) memset(ret, 0, size);
    return ret;
}
kmCall(0x807baa28, NewZeroed);

//Odds: the game's ItemSlot.bin (and course .slt files) have 19 rows. Hand the game a copy with ITEM_COUNT rows.
//Layout: u8 tableCount, then per table u8 columns, u8 rows, rows * columns u8 weights (item-major, 200 per column).
enum { SPECIAL_TABLE = 5, EXPANDED_CAPACITY = 0x900 };

//Bowser's Shell odds per place, 1st to 12th, out of 200 (2 = 1%): never for the leaders, likelier further back,
//always below the blue shell's best (15). Tables with fewer columns (battle) read it at evenly spread places.
static const u8 bowserOdds[12] = { 0, 0, 1, 2, 4, 6, 8, 10, 12, 12, 12, 12 };

struct ExpandedFile {
    const void* src;
    u32 size;
    u32 data[EXPANDED_CAPACITY / 4];
};
static ExpandedFile expanded[2];
static u32 nextSlot = 0;

//With items turned off, a place can be left with none (1st place with only Blue Shells on). It then gets the odds of the nearest
//place that has some, and if there is none (or it is a box with a guaranteed item), the items that are on, all as likely
static bool IsColumnEmpty(const u8* weights, u32 cols, u32 col) {
    for(int row = 0; row < ITEM_COUNT; ++row) if(weights[row * cols + col] != 0) return false;
    return true;
}

static void FillEmptyColumns(u8* weights, u32 cols, bool useNeighbours) {
    if(System::sInstance->disabledItems == 0) return;
    bool isEmpty[0x100];
    for(int col = 0; col < cols; ++col) isEmpty[col] = IsColumnEmpty(weights, cols, col);
    for(int col = 0; col < cols; ++col) {
        if(!isEmpty[col]) continue;
        int src = -1;
        for(int distance = 1; useNeighbours && src < 0 && distance < cols; ++distance) {
            if(col + distance < cols && !isEmpty[col + distance]) src = col + distance;
            else if(col - distance >= 0 && !isEmpty[col - distance]) src = col - distance;
        }
        if(src < 0) FillEmptyColumn(&weights[col], cols);
        else for(int row = 0; row < ITEM_COUNT; ++row) weights[row * cols + col] = weights[row * cols + src];
    }
}

//The game picks a random number below the sum of a column, so an item at 0 can never be picked and the others
//share its chance in proportion. The file is expanded again for every race, so the setting always applies.
static u32 Expand(const u8* src, u32 srcSize, u8* dst) {
    if(srcSize < 1) return 0;
    const u32 tableCount = src[0];
    u32 in = 1;
    u32 needed = 1;
    for(int table = 0; table < tableCount; ++table) {
        if(in + 2 > srcSize) return 0;
        const u32 cols = src[in];
        const u32 rows = src[in + 1];
        if(rows != VANILLA_ITEM_COUNT) return 0; //already expanded or unknown: leave it
        in += 2 + cols * rows;
        if(in > srcSize) return 0;
        needed += 2 + cols * ITEM_COUNT;
    }
    if(needed > EXPANDED_CAPACITY) return 0;

    dst[0] = tableCount;
    in = 1;
    u32 out = 1;
    for(int table = 0; table < tableCount; ++table) {
        const u32 cols = src[in];
        const u32 rows = src[in + 1];
        dst[out] = cols;
        dst[out + 1] = ITEM_COUNT;
        u8* weights = &dst[out + 2];
        memcpy(weights, &src[in + 2], cols * rows);
        memset(&weights[cols * rows], 0, cols * (ITEM_COUNT - rows));
        for(int row = 0; row < rows; ++row) {
            if(NewItems::IsItemDisabled(static_cast<ItemId>(row))) memset(&weights[row * cols], 0, cols);
        }

        //Each point for Bowser's Shell comes from whatever is the most likely item in that column at the time,
        //so every column still adds up the same.
        //The special table's columns are guaranteed items and stay as they are.
        if(table != SPECIAL_TABLE && !NewItems::IsItemDisabled(BOWSER_SHELL)) {
            for(int col = 0; col < cols; ++col) {
#ifdef BOWSER_TEST
                //Test build: every item box gives Bowser's Shell, in any place. One point stays on the
                //green shell so the item count without the triples (rows 0x10+) never sums to zero.
                u32 total = 0;
                for(int row = 0; row < ITEM_COUNT; ++row) {
                    total += weights[row * cols + col];
                    weights[row * cols + col] = 0;
                }
                if(total > 1) {
                    weights[GREEN_SHELL * cols + col] = 1;
                    weights[BOWSER_SHELL * cols + col] = total - 1;
                }
                else weights[GREEN_SHELL * cols + col] = total;
                continue;
#endif
                const u32 place = cols > 1 ? col * 11 / (cols - 1) : 0;
                for(int point = 0; point < bowserOdds[place]; ++point) {
                    u32 top = 0;
                    for(int row = 1; row < rows; ++row) {
                        if(weights[row * cols + col] > weights[top * cols + col]) top = row;
                    }
                    if(weights[top * cols + col] <= 1) break;
                    --weights[top * cols + col];
                    ++weights[BOWSER_SHELL * cols + col];
                }
            }
        }
        FillEmptyColumns(weights, cols, table != SPECIAL_TABLE);
        in += 2 + cols * rows;
        out += 2 + cols * ITEM_COUNT;
    }
    return out;
}

static void* GetItemSlotFile(const ArchiveMgr* mgr, ArchiveSource source, const char* name, u32* size) {
    u32 realSize = 0;
    void* file = mgr->GetFile(source, name, &realSize);
    if(size != nullptr) *size = realSize;
    if(file == nullptr) return file;

    ExpandedFile* slot = nullptr;
    for(int i = 0; i < 2; ++i) if(expanded[i].src == file) slot = &expanded[i];
    if(slot == nullptr) {
        slot = &expanded[nextSlot];
        nextSlot = (nextSlot + 1) % 2;
    }
    const u32 newSize = Expand(static_cast<const u8*>(file), realSize, reinterpret_cast<u8*>(slot->data));
    if(newSize == 0) {
        slot->src = nullptr;
        return file;
    }
    slot->src = file;
    slot->size = newSize;
    if(size != nullptr) *size = newSize;
    return slot->data;
}
//Every ItemSlot load: course .slt first (source 1), then the common ItemSlot.bin (source 0)
kmCall(0x807bb010, GetItemSlotFile);
kmCall(0x807bb030, GetItemSlotFile);
kmCall(0x807bb108, GetItemSlotFile);
kmCall(0x807bb128, GetItemSlotFile);
kmCall(0x807bb1dc, GetItemSlotFile);
kmCall(0x807bb200, GetItemSlotFile);
kmCall(0x807bb51c, GetItemSlotFile);
kmCall(0x807bb53c, GetItemSlotFile);
kmCall(0x807bbac4, GetItemSlotFile);
kmCall(0x807bbae4, GetItemSlotFile);
kmCall(0x807bbb38, GetItemSlotFile);
kmCall(0x807bbb58, GetItemSlotFile);
kmCall(0x807bbdb4, GetItemSlotFile);
kmCall(0x807bbdd4, GetItemSlotFile);
kmCall(0x807bbf30, GetItemSlotFile);
kmCall(0x807bbf50, GetItemSlotFile);
kmCall(0x807bc038, GetItemSlotFile);
kmCall(0x807bc05c, GetItemSlotFile);

}//namespace NewItems
}//namespace Pulsar
