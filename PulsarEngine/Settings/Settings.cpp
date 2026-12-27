#include <Settings/Settings.hpp>
#include <PulsarSystem.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <IO/IO.hpp>

namespace Pulsar {
namespace Settings {

DoFuncsHook* Hook::settingsHooks = nullptr;

Mgr* Mgr::sInstance = nullptr;

void Mgr::SaveTask(void*) {
    sInstance->Save();
}

int Mgr::GetSettingsBinSize(u32 trackCount) const {

    u32 size = sizeof(BinaryHeader) + sizeof(u32) * (Binary::sectionCount - 1)
        + sizeof(PagesHolder) + sizeof(Page) * (this->pulsarPageCount + this->userPageCount - 1)
        + sizeof(MiscParams)
        + sizeof(TrophiesHolder) + sizeof(TrackTrophy) * (trackCount - 1)
        + sizeof(GPSection) + sizeof(GPCupStatus) * (trackCount / 4 - 1);
    return size;
}

void Mgr::Save() {
    IO* io = IO::sInstance;
    io->OpenFile(this->filePath, FILE_MODE_WRITE);
    io->Overwrite(this->rawBin->header.fileSize, this->rawBin);
    io->Close();
};

void Mgr::Init(const u16* totalTrophyCount, const char* path/*, const char *curMagic, u32 curVersion*/) {
    this->pulsarPageCount = Settings::Params::pulsarPageCount;
    this->userPageCount = Settings::Params::userPageCount;

    for(int i = 0; i < 4; ++i) this->totalTrophyCount[i] = totalTrophyCount[i];
    strncpy(this->filePath, path, IOS::ipcMaxPath);

    const u32 trackCount = CupsConfig::sInstance->GetEffectiveTrackCount();
    const u32 size = this->GetSettingsBinSize(trackCount);
    System* system = System::sInstance;
    IO* io = IO::sInstance;

    Binary* buffer;
    bool ret = io->OpenFile(this->filePath, FILE_MODE_READ_WRITE);
    if(!ret) {
        io->CreateAndOpen(this->filePath, FILE_MODE_READ_WRITE);
    }
    else {
        alignas(0x20) BinaryHeader header;
        ret = io->Read(sizeof(BinaryHeader), &header) == sizeof(BinaryHeader);
        if(header.magic != Binary::binMagic || header.fileSize < sizeof(BinaryHeader) || header.fileSize > 0x40000) ret = false;
        else {
            buffer = io->Alloc<Binary>(header.fileSize);
            io->Seek(0);
            io->Read(header.fileSize, buffer);
            if(header.version != Binary::curVersion) {
                buffer = this->CreateFromOld(buffer);
                if(buffer == nullptr) ret = false;
            }
        }
    }
    if(!ret) {
        buffer = io->Alloc<Binary>(size);
        memset(buffer, 0, size);
        new(buffer) Binary(this->pulsarPageCount, this->userPageCount, trackCount);
    }

    //(trophy counts are clamped to the pack's total in AdjustSections, after the file has been checked)
    this->rawBin = buffer;
    this->AdjustSections();
    io->Overwrite(this->rawBin->header.fileSize, this->rawBin);
    io->Close();
}

TrackTrophy* Mgr::FindTrackTrophy(u32 crc32, TTMode mode) const {
    u32 trackCount = this->rawBin->GetSection<MiscParams>().trackCount;
    TrophiesHolder& trophiesHolder = this->rawBin->GetSection<TrophiesHolder>();

    for(int i = 0; i < trackCount; ++i) if(trophiesHolder.trophies[i].crc32 == crc32) {
        return &trophiesHolder.trophies[i];
    }
    return nullptr;
}

void Mgr::AddTrophy(u32 crc32, TTMode mode) {
    TrackTrophy* trophy = this->FindTrackTrophy(crc32, mode);
    if(trophy != nullptr && !trophy->hastrophy[mode]) {
        ++(this->rawBin->GetSection<TrophiesHolder>().trophyCount[mode]);
        trophy->hastrophy[mode] = true;
    }
}

bool Mgr::HasTrophy(u32 crc32, TTMode mode) const {
    const TrackTrophy* trophy = this->FindTrackTrophy(crc32, mode);
    if(trophy != nullptr && trophy->hastrophy[mode]) return true;
    return false;
}

bool Mgr::HasTrophy(PulsarId id, TTMode mode) const {
    return this->HasTrophy(CupsConfig::sInstance->GetCRC32(id), mode);
}

u8 Mgr::GetSettingValue(Type type, u32 setting) const {
    return this->rawBin->GetSection<PagesHolder>().pages[type].settings[setting];
}
u8 Mgr::GetUserSettingValue(UserType type, u32 setting) const {
    const PagesHolder& pagesHolder = this->rawBin->GetSection<PagesHolder>();
    return pagesHolder.pages[type + pagesHolder.pulsarPageCount].settings[setting];
}

void Mgr::SetSettingValue(Type type, u32 setting, u8 value) {
    this->rawBin->GetSection<PagesHolder>().pages[type].settings[setting] = value;
}
void Mgr::SetUserSettingValue(UserType type, u32 setting, u8 value) {
    PagesHolder& pagesHolder = this->rawBin->GetSection<PagesHolder>();
    pagesHolder.pages[type + pagesHolder.pulsarPageCount].settings[setting] = value;
}

//MKWRO: rebuilds the settings binary for the current pack instead of resizing it in place.
//The original in-place version could write more trophy entries than the resized section holds
//(for example when the old file's trophy list did not line up with the new track list), which overwrote
//the GP section header; the next resize then trusted that header's size and crashed at boot.
//Every section of the old file is now checked before anything is copied from it.
static const SectionHeader* GetValidSection(const BinaryHeader& header, u32 sectionIdx, u32 magic, u32 minSize) {
    const void* bin = &header; //the header is at the start of the binary
    if(header.sectionCount != 4 || sectionIdx >= header.sectionCount) return nullptr;
    const u32 offset = header.offsets[sectionIdx];
    if(offset < sizeof(BinaryHeader) || offset + sizeof(SectionHeader) > header.fileSize) return nullptr;
    const SectionHeader* section = reinterpret_cast<const SectionHeader*>(ut::AddU32ToPtr(bin, offset));
    if(section->magic != magic || section->size < minSize || offset + section->size > header.fileSize) return nullptr;
    return section;
}

void Mgr::AdjustSections() {
    Binary* oldBin = this->rawBin;
    const CupsConfig* cupsConfig = CupsConfig::sInstance;
    const u32 trackCount = cupsConfig->GetEffectiveTrackCount();
    const u32 cupCount = trackCount / 4;

    const u32 size = this->GetSettingsBinSize(trackCount);
    Binary* bin = IO::sInstance->Alloc<Binary>(size);
    memset(bin, 0, size);
    new(bin) Binary(this->pulsarPageCount, this->userPageCount, trackCount);

    //PAGES: keep every page both files have
    const PagesHolder* oldPages = reinterpret_cast<const PagesHolder*>(
        GetValidSection(oldBin->header, PagesHolder::index, PagesHolder::pageMagic, sizeof(SectionHeader) + 8));
    if(oldPages != nullptr) {
        const u32 oldPulsar = oldPages->pulsarPageCount;
        const u32 oldUser = oldPages->userPageCount;
        if(sizeof(SectionHeader) + 8 + sizeof(Page) * (oldPulsar + oldUser) <= oldPages->header.size) {
            PagesHolder& pages = bin->GetSection<PagesHolder>();
            const u32 pulsarCount = ut::Min(oldPulsar, this->pulsarPageCount);
            const u32 userCount = ut::Min(oldUser, this->userPageCount);
            memcpy(&pages.pages[0], &oldPages->pages[0], sizeof(Page) * pulsarCount);
            memcpy(&pages.pages[this->pulsarPageCount], &oldPages->pages[oldPulsar], sizeof(Page) * userCount);
        }
    }

    //MISC: keep the last selected cup unless the pack got smaller
    const MiscParams* oldParams = reinterpret_cast<const MiscParams*>(
        GetValidSection(oldBin->header, MiscParams::index, MiscParams::miscMagic, sizeof(MiscParams)));
    if(oldParams != nullptr) {
        MiscParams& params = bin->GetSection<MiscParams>();
        memcpy(params.reserved, oldParams->reserved, sizeof(params.reserved));
        if(oldParams->trackCount <= trackCount) params.lastSelectedCup = oldParams->lastSelectedCup;
    }

    //TROPHIES: one entry per track of the current pack, carried over by checksum
    const TrophiesHolder* oldTrophies = reinterpret_cast<const TrophiesHolder*>(
        GetValidSection(oldBin->header, TrophiesHolder::index, TrophiesHolder::tropMagic, sizeof(SectionHeader) + 8));
    u32 oldTrophyCount = 0;
    if(oldTrophies != nullptr) oldTrophyCount = (oldTrophies->header.size - sizeof(SectionHeader) - 8) / sizeof(TrackTrophy);
    TrophiesHolder& trophies = bin->GetSection<TrophiesHolder>();
    for(int mode = 0; mode < 4; ++mode) trophies.trophyCount[mode] = 0;
    for(u32 curNew = 0; curNew < trackCount; ++curNew) {
        TrackTrophy& dest = trophies.trophies[curNew];
        dest.crc32 = cupsConfig->GetCRC32(cupsConfig->ConvertTrack_IdxToPulsarId(curNew));
        for(int mode = 0; mode < 4; ++mode) dest.hastrophy[mode] = false;
        bool isDuplicate = false; //trophy lookups only ever find the first entry with a checksum
        for(u32 prev = 0; prev < curNew; ++prev) if(trophies.trophies[prev].crc32 == dest.crc32) {
            isDuplicate = true;
            break;
        }
        if(isDuplicate) continue;
        for(u32 curOld = 0; curOld < oldTrophyCount; ++curOld) {
            const TrackTrophy& src = oldTrophies->trophies[curOld];
            if(src.crc32 == dest.crc32) {
                for(int mode = 0; mode < 4; ++mode) {
                    dest.hastrophy[mode] = src.hastrophy[mode] == true;
                    if(dest.hastrophy[mode]) ++trophies.trophyCount[mode];
                }
                break;
            }
        }
    }
    for(int mode = 0; mode < 4; ++mode) {
        const u16 total = this->GetTotalTrophyCount(static_cast<TTMode>(mode));
        if(trophies.trophyCount[mode] > total) trophies.trophyCount[mode] = total;
    }

    //GP: results are stored per cup index
    const GPSection* oldGp = reinterpret_cast<const GPSection*>(
        GetValidSection(oldBin->header, GPSection::index, GPSection::gpMagic, sizeof(SectionHeader)));
    if(oldGp != nullptr) {
        const u32 oldCupCount = (oldGp->header.size - sizeof(SectionHeader)) / sizeof(GPCupStatus);
        memcpy(&bin->GetSection<GPSection>().gpStatus[0], &oldGp->gpStatus[0], sizeof(GPCupStatus) * ut::Min(oldCupCount, cupCount));
    }

    this->rawBin = bin;
    delete oldBin;
}


Binary* Mgr::CreateFromOld(const Binary* old) {
    Binary* ret;
    const u32 version = old->header.version;
    if(version < 2) ret = nullptr;
    else {
        const PagesHolderV1* oldPages;
        const MiscParams* oldParams;
        const TrophiesHolder* oldTrophies;

        if(version == 2) {
            const BinaryHeaderV1& oldHeader = reinterpret_cast<const BinaryHeaderV1&>(old->header);
            oldPages = reinterpret_cast<const PagesHolderV1*>(ut::AddU32ToPtr(old, oldHeader.offsetToPages));
            oldParams = reinterpret_cast<const MiscParams*>(ut::AddU32ToPtr(old, oldHeader.offsetToMisc));
            oldTrophies = reinterpret_cast<const TrophiesHolder*>(ut::AddU32ToPtr(old, oldHeader.offsetToTrophies));
        }
        else { //version 3
            oldPages = reinterpret_cast<const PagesHolderV1*>(&old->GetSection<PagesHolder>()); //since GetSection uses offset, this reinterpret_cast is completely safe
            oldParams = &old->GetSection<MiscParams>();
            oldTrophies = &old->GetSection<TrophiesHolder>();
        }
        const u32 pageCount = ut::Min(this->pulsarPageCount, oldPages->pageCount); //we use the minimum here, it's fine if some settings are lost
        const u32 trackCount = oldParams->trackCount; //we use the old track count to preserve all trophies
        ret = IO::sInstance->Alloc<Binary>(this->GetSettingsBinSize(trackCount));
        new(ret) Binary(pageCount, 0, trackCount); //this didn't have userPageCount

        //PAGES, version 4 modifies the header and adds user pages so just copy the pulsar pages
        PagesHolder& pages = ret->GetSection<PagesHolder>();
        memcpy(&pages.pages[0], &oldPages->pages[0], pageCount * sizeof(Page));

        //MISC, unchanged from 2/3 to 4
        MiscParams& params = ret->GetSection<MiscParams>();
        memcpy(&params, oldParams, params.header.size);

        //TROPHIES, unchanged from 2/3 to 4
        TrophiesHolder& trophies = ret->GetSection<TrophiesHolder>();
        memcpy(&trophies, oldTrophies, trophies.header.size);

        //GP
        GPSection& gp = ret->GetSection<GPSection>(); //create GPSection
        if(version == 2) {
            const u32 cupCount = trackCount / 4;
            memset(&gp.gpStatus[0], 0xFF, sizeof(GPCupStatus) * cupCount);
        }
        else if(version == 3) {
            const GPSection& oldGp = old->GetSection<GPSection>();
            memcpy(&gp, &oldGp, oldGp.header.size);
        }

    }
    delete old;
    return ret;
}

void Mgr::SaveGPResult(RKSYSRequester* requester, u32 r4, u32 r5, u32 r6, u32 r7, u32 r8, u32 r9, bool isNew) {
    const PulsarCupId id = CupsConfig::sInstance->lastSelectedCup;
    if(!CupsConfig::IsRegCup(id)) {
        const u32 realCupId = CupsConfig::ConvertCup_PulsarIdToRealId(id);
        const GPRank rank = Racedata::sInstance->awardScenario.players[0].ComputeGPRank();
        register u32 trophy;
        asm(mr trophy, r31;);
        register u32 cc;
        asm(mr cc, r29;);

        Mgr* self = Mgr::sInstance;
        GPSection& gp = self->rawBin->GetSection<GPSection>();
        u8 newStatus = trophy | (rank << 2);

        const u8 oldStatus = gp.gpStatus[realCupId].gpCCStatus[cc];
        bool isNew = false;
        if(oldStatus == 0xFF) isNew = true;
        else {
            const GPRank oldRank = ComputeRankFromStatus(oldStatus);
            const u32 oldTrophy = ComputeTrophyFromStatus(oldStatus);

            if(trophy < oldTrophy) isNew = true;
            else if(trophy == oldTrophy && rank < oldRank) isNew = true;
        }
        if(isNew) {
            gp.gpStatus[realCupId].gpCCStatus[cc] = newStatus;
            self->RequestSave();
        }
    }
    else if(isNew) requester->NotifyNewLicenseContent();
}
kmWrite32(0x805bd1d4, 0x418200d8);
kmCall(0x805bd2ac, Mgr::SaveGPResult);

} //namespace Settings
} //namespace Pulsar


