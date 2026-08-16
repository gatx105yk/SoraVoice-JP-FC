#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <thread>
#include <chrono>

#include "sora_voice.h"

#include <cstdlib>
#include <deque>
#include <filesystem>
#include <string>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "core/load_config.h"
#include "core/rnd_voice.h"
#include "core/voice_id_mapping.h"
#include "core/talk_hook.h"
#include "core/voice_table.h"
#include "global/global.h"
#include "player/player.h"
#include "utils/build_date.h"
#include "utils/create_dsound.h"
#include "utils/log.h"
#include "utils/win_title.h"

namespace {
enum {
    kOK = 0,
    kError = -1
};
constexpr int kNumMapping = sizeof(kVoiceIdMapping) / sizeof(*kVoiceIdMapping);
constexpr int kBgmVoiceIdLen = 6;
static_assert(kBgmVoiceIdLen > kMaxVoiceIdLenNeedMapping, "kBgmVoiceIdLen <= kMaxVoiceIdLenNeedMapping !!!");
constexpr int kBgmVoiceFilenameLen = 4;
constexpr int kOriVoiceIdLen = 4;
constexpr char kVoicePrefixOri[] = "data/se/ed7v";
constexpr char kVoicePrefixED6[] = "voice/%s/ch%s.%s";
constexpr char kVoicePrefixBGM[] = "voice/%s/ed%s.%s";
constexpr char kVoicePrefixZA[] = "voice/%s/v%s.%s";
constexpr char kVoiceDir[] = "voice/%s";
constexpr char kAttrs[][4] = { "at9", "ogg", "wav" };
constexpr char kConfigFilename[] = "voice/ed_voice.ini";
constexpr int kAoRndVoiceDelayMs = 1000;
// A dialog left untouched this long is assumed abandoned, so its remaining
// page voices are dropped rather than fired at whatever comes next.
constexpr int kPendingPageTimeoutSec = 120;

constexpr const char* kInfo[] = { " - SoraVoice (Lite) ", kBuildDate };
}

namespace {
using player::Player;

class SoraVoiceImpl;
SoraVoiceImpl* g_impl_for_hook = nullptr;
void HookPlayThunk(const char* vids, int count);

class SoraVoiceImpl : public SoraVoice {
public:
    SoraVoiceImpl(const std::string& title, const std::string& built_date,
                  std::vector<std::unique_ptr<char[]>>&& movable_strs);
    int Play(uint8_t* b) override;
    int Stop() override;

private:
    // Starts a voice from its raw tag digits. Shared by the tag path, the
    // talk hook, and the page queue.
    int PlayDigits(const std::string& digits);

public:
    void PlayFromTable(const char* vids, int count);

private:

    const std::string title_;
    const std::string built_date_;
    const std::vector<std::unique_ptr<char[]>> movable_strs_;
    Signals* const sigs_;
    Config* const config_;
    const Info* const info_;
    std::unique_ptr<Player> player_;

    std::vector<std::string> attrs_;
    std::unordered_set<Player::PlayId> playing_;
    std::mutex mtx_playing_;

    // Voice id currently playing, so a table hit right after the tag that
    // started it does not stop and restart the same file.
    std::string playing_vid_;

    // Voices for the later pages of the message the table just matched. A
    // page break carries no '#' of its own, so the text hook never fires for
    // it; instead the dialog SE hook pops one of these each time the player
    // advances. Dropped if the dialog is left alone for a long time, so a
    // scene that ends early cannot leak voices into the next one.
    std::deque<std::string> pending_pages_;
    std::chrono::steady_clock::time_point pending_at_;
    std::mutex mtx_pending_;

    void SetPendingPages(const char* vids, int count);
    std::string TakePendingPage();
    void ClearPendingPages();

public:
    bool IsValid() const {
        return is_valid_;
    }

private:
    bool is_valid_ = false;

    SoraVoiceImpl(const SoraVoiceImpl&) = delete;
    SoraVoiceImpl operator=(const SoraVoiceImpl&) = delete;
    SoraVoiceImpl(SoraVoiceImpl&&) = delete;
    SoraVoiceImpl operator=(SoraVoiceImpl&&) = delete;
};

SoraVoiceImpl::SoraVoiceImpl(const std::string& title, const std::string& built_date,
                             std::vector<std::unique_ptr<char[]>>&& movable_strs)
    : title_{ title }, built_date_{ built_date }, movable_strs_{ std::move(movable_strs) },
      sigs_{ &global.sigs }, config_{ &global.config }, info_{ &global.info } {
    LOG("Game = %d", info_->game);

    if (!global.addrs.pHwnd || !*global.addrs.pHwnd) {
        LOG("No hwnd.");
        return;
    }
    LOG("pHwnd = 0x%08X, Hwnd = 0x%08X",
        (unsigned)global.addrs.pHwnd, (unsigned)*global.addrs.pHwnd);
    // waveOut backend: do NOT create a DirectSound device at all. Playing the voice through
    // DirectSound is what contended with the game's BGM on XP hardware mixing (HDMI drop / crackle);
    // waveOut is always software-mixed, so this sidesteps the whole issue without any global setting.
    LOG("Player Creating (waveOut backend, no DirectSound device)...");
    player_ = Player::GetPlayer(nullptr);
    if (!player_) {
        LOG("Player Create Failed!");
        return;
    }
    LOG("Player Create Succeeded.");

    voice_table::Load();
    voice_table::LoadExcludes();
    voice_table::LoadFollows();
    if (info_->game == GameSora && voice_table::IsLoaded()) {
        g_impl_for_hook = this;
        talk_hook::SetPlayCallback(&HookPlayThunk);
        talk_hook::Install();
    }

    core::LoadConfig(config_, kConfigFilename);
    if (config_->volume > player::kVolumeMax) {
        config_->volume = player::kVolumeMax;
    }
    if (config_->volume < 0) {
        config_->volume = 0;
    }
    core::SaveConfig(config_, kConfigFilename, info_);
    LOG("Config:\n"
        "    Volume = %d\n"
        "    DisableTextSe = %d\n"
        "    DisableDialogSe = %d\n"
        "    DisableAoOriVoice = %d",
        config_->volume, config_->disable_text_se, config_->disable_ao_ori_voice,
        config_->disable_ao_ori_voice);
    player_->SetVolume(config_->volume);

    memset(sigs_, 0, sizeof(*sigs_));
    is_valid_ = true;

    if (config_->show_info) {
        std::string win_title = utils::GetWinTitle(*global.addrs.pHwnd);
        LOG("Window title: %s", title.c_str());
        for (auto info : kInfo) {
            win_title.append(info);
        }
        if (utils::SetWinTitle(*global.addrs.pHwnd, win_title)) {
            LOG("New window title: %s", win_title.c_str());
        }
    }

    char dirname[128];
    for (int i = 0; i < sizeof(kAttrs) / sizeof(*kAttrs); i++) {
        std::snprintf(dirname, sizeof(dirname), kVoiceDir, kAttrs[i]);
        if (std::filesystem::is_directory(dirname)) {
            LOG("Add voice directory: %s", kAttrs[i]);
            attrs_.push_back(kAttrs[i]);
        }
    }

    if (info_->game == GameAo) {
        LOG("Play random voice for ao...");
        player_->Play(core::GetRandomVoice(), nullptr, kAoRndVoiceDelayMs);
    }

    // In-game voice volume hotkeys:
    //   Page Up   raise volume (+5),   Page Down  lower volume (-5).
    // Active only while the game window is focused; change is saved to voice/ed_voice.ini
    // and shown in the title bar so it can be confirmed at a glance.
    {
        HWND hwnd = reinterpret_cast<HWND>(*global.addrs.pHwnd);
        std::string base_title = utils::GetWinTitle(*global.addrs.pHwnd);
        std::thread([this, hwnd, base_title]() {
            bool prev_up = false, prev_dn = false;
            const int step = 5;
            while (true) {
                Sleep(30);
                if (GetForegroundWindow() != hwnd) {
                    prev_up = prev_dn = false;
                    continue;
                }
                bool up = (GetAsyncKeyState(VK_PRIOR) & 0x8000) != 0;  // Page Up  -> raise
                bool dn = (GetAsyncKeyState(VK_NEXT) & 0x8000) != 0;   // Page Down -> lower
                int newvol = config_->volume;
                if (up && !prev_up) newvol += step;
                if (dn && !prev_dn) newvol -= step;
                prev_up = up;
                prev_dn = dn;
                if (newvol > player::kVolumeMax) newvol = player::kVolumeMax;
                if (newvol < 0) newvol = 0;
                if (newvol != config_->volume) {
                    config_->volume = newvol;
                    player_->SetVolume(newvol);
                    core::SaveConfig(config_, kConfigFilename, info_);
                    if (hwnd) {
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "  [Voice Volume: %d]", newvol);
                        utils::SetWinTitle(hwnd, base_title + buf);
                    }
                }
            }
        }).detach();
    }
}
int SoraVoiceImpl::Play(uint8_t* b) {
    if (*b != '#') {
        return kError;
    }
    uint8_t* const head = b;
    b++;

    int num_vid = 0;
    uint8_t* e = b;
    for (int i = 0; i < kMaxVoiceIdLen; i++, e++) {
        if (*e < '0' || *e > '9') {
            break;
        }
        num_vid *= 10;
        num_vid += *e - '0';
    }
    if (*e == 'V' && e - b == kOriVoiceIdLen && info_->game == GameAo) {
        if (config_->disable_ao_ori_voice) {
            LOG("Disable ori voice: %s", std::string(b, e).c_str());
            for (uint8_t* t = b; t < e; t++) {
                *t = '0';
            }
        } else {
            LOG("Ori voice: %s, stop current playing", std::string(b, e).c_str());
            player_->StopAll();
            return kError;
        }
    }

    if (*e != 'v' || b == e) {
        // Not a voice tag. Messages that carry none are handled by the talk
        // hook, which gets an exact position from the VM instead of guessing
        // from the text.
        return kError;
    }
    // Any pages queued by an earlier tagless message belong to a dialog that
    // is over by now.
    ClearPendingPages();
    return PlayDigits(std::string(b, e));
}

// Called by the talk hook for every message the VM is about to draw.
void SoraVoiceImpl::PlayFromTable(const char* vids, int count) {
    if (!vids || count <= 0) return;
    const std::string first(vids);
    if (first.empty()) {
        // This message opens on a page with no voice but has one further in.
        // Queue the rest anyway so the pages stay in step with the dialog.
        SetPendingPages(vids, count);
        return;
    }
    {
        std::scoped_lock lock(mtx_playing_);
        if (!playing_.empty() && playing_vid_ == first) {
            return;   // the tag in this scena already started it
        }
    }
    if (PlayDigits(first) == kOK) {
        SetPendingPages(vids, count);
    } else {
        ClearPendingPages();
    }
}

void SoraVoiceImpl::SetPendingPages(const char* vids, int count) {
    std::scoped_lock lock(mtx_pending_);
    pending_pages_.clear();
    for (int i = 1; i < count; i++) {
        pending_pages_.emplace_back(vids + (size_t)i * voice_table::kVidLen);
    }
    pending_at_ = std::chrono::steady_clock::now();
}

std::string SoraVoiceImpl::TakePendingPage() {
    std::scoped_lock lock(mtx_pending_);
    if (pending_pages_.empty()) {
        return std::string();
    }
    auto idle = std::chrono::steady_clock::now() - pending_at_;
    if (idle > std::chrono::seconds(kPendingPageTimeoutSec)) {
        LOG("VoiceTable: dropping %d stale queued page(s)", (int)pending_pages_.size());
        pending_pages_.clear();
        return std::string();
    }
    std::string v = std::move(pending_pages_.front());
    pending_pages_.pop_front();
    pending_at_ = std::chrono::steady_clock::now();
    return v;
}

void SoraVoiceImpl::ClearPendingPages() {
    std::scoped_lock lock(mtx_pending_);
    pending_pages_.clear();
}

void HookPlayThunk(const char* vids, int count) {
    if (g_impl_for_hook) g_impl_for_hook->PlayFromTable(vids, count);
}

int SoraVoiceImpl::PlayDigits(const std::string& digits) {
    const std::string raw_vid = digits;
    std::string vid = digits;
    int num_vid = std::atoi(digits.c_str());

    const int vid_len = (int)vid.length();
    LOG("input Voice ID is '%s'", vid.c_str());
    LOG("The max length of voice id need mapping is %d", kMaxVoiceIdLenNeedMapping);
    if (info_->game != GameAo && info_->game != GameZero
        && vid_len <= kMaxVoiceIdLenNeedMapping) {
        num_vid += kVoiceIdAdjustAdder[vid_len];
        LOG("Adjusted Voice ID is %d", num_vid);
        LOG("Number of mapping is %d", kNumMapping);
        if (num_vid >= kNumMapping) {
            LOG("Adjusted Voice ID is out of the range of Mapping");
            return kError;
        }

        vid = kVoiceIdMapping[num_vid];
        if (vid.empty()) {
            LOG("Mapping Voice ID is empty");
            return kError;
        }
    }

    // The excluded list is keyed on the resolved 10-digit id, so this has to sit
    // after the mapping -- a scena tag arrives as a short id and would never match.
    if (voice_table::IsExcluded(vid.c_str())) {
        LOG("Voice %s is excluded (the line and the voice disagree), skipping", vid.c_str());
        return kError;
    }

    const char* prefix =
            (info_->game == GameAo || info_->game == GameZero) ? kVoicePrefixZA
                              : vid.length() == kBgmVoiceIdLen ? kVoicePrefixBGM
                                                               : kVoicePrefixED6;

    if (info_->game != GameAo && info_->game != GameZero
        && vid.length() == kBgmVoiceIdLen) {
        vid = vid.substr(kBgmVoiceIdLen - kBgmVoiceFilenameLen);
    }

    std::vector<std::string> filenames;
    char filename[128];
    for (const auto& attr: attrs_) {
        std::snprintf(filename, sizeof(filename), prefix, attr.c_str(), vid.c_str(), attr.c_str());
        filenames.push_back(filename);
    }

    auto _t_stopall_begin = std::chrono::steady_clock::now();
    player_->StopAll();
    auto _t_stopall_end = std::chrono::steady_clock::now();
    LOG("[MAINTHREAD] StopAll took %lld us (runs on game thread; if long => BGM drop) [voice=%s]",
        (long long)std::chrono::duration_cast<std::chrono::microseconds>(_t_stopall_end - _t_stopall_begin).count(),
        vid.c_str());
    {
        std::scoped_lock lock(mtx_playing_);
        // Evolution split some of the game's lines into two recordings; the second
        // has no tag of its own, so start it here the moment the first ends. Only
        // on a natural end -- if the player advanced the dialog or something went
        // wrong, the rest of the line is no longer wanted.
        const char* f = voice_table::FollowUp(vid.c_str());
        const std::string follow = f ? f : std::string();

        auto play_id = player_->Play(filenames,
                                     [this, follow](Player::PlayId play_id, Player::StopType stop_type) {
                LOG("PlayID: %d, stopped, type: %d", play_id, stop_type);
                bool idle = false;
                {
                    std::scoped_lock lock(mtx_playing_);
                    playing_.erase(play_id);
                    idle = playing_.empty();
                    if (idle) {
                        sigs_->no_textse = 0;
                        if (stop_type == Player::StopType::Error) {
                            sigs_->no_dlgse = 0;
                        }
                    }
                }
                if (!follow.empty() && idle && stop_type == Player::StopType::PlayEnd) {
                    LOG("VoiceTable: split line -> %s", follow.c_str());
                    PlayDigits(follow);
                }
            });
        playing_.insert(play_id);
        playing_vid_ = raw_vid;
        sigs_->no_dlgse = 1;
        sigs_->no_textse = 1;
    }
    return kOK;
}
int SoraVoiceImpl::Stop() {
    // This is the dialog SE hook, which the game fires once just before each
    // page of a message is drawn -- the only signal we get that the player
    // advanced past a page break.
    std::string next = TakePendingPage();

    int r = player_->StopAll();

    if (!next.empty()) {
        LOG("VoiceTable: page advance -> %s", next.c_str());
        PlayDigits(next);
    }
    return r;
}
// SoraVoiceImpl
}  // namespace

std::unique_ptr<SoraVoice> SoraVoice::GetSoraVoice(
        const std::string& title, const std::string& built_date,
        std::vector<std::unique_ptr<char[]>>&& movable_strs) {
    auto sora_voice = std::make_unique<SoraVoiceImpl>(title, built_date, std::move(movable_strs));
    return sora_voice->IsValid() ? std::move(sora_voice) : nullptr;
}
