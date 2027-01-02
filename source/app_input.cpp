// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "app.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {

void App::closeRunning() {
    std::string error;
    const bool closed = p_.closeApp(running_, error);
    home_.setStatus(closed ? tr("Closed.") : error, !closed);
    checkRunning();
}

// To the group that was picked on the home screen, or a new one.
void App::moveToGroupOf(const AppEntry& e) {
    int group = home_.group();
    std::string name;
    if (group < 0) {
        if (!p_.keyboard(tr("Name of the new group"), "", 24, name)) return;
        if (name.empty()) name = tr("New group");
        group = findGroup(layout_, name);  // a name that is there already: that one
    } else {
        name = layout_.groups[size_t(group)].name;
    }
    toGroup(e, group, name);
    home_.setStatus(name.empty() ? trf("{0} is in the other group now.", e.name) : trf("{0} is in {1} now.", e.name, name), false);
}

// The app that was picked on the Updates page. Those only the HB App Store can update open the store.
void App::updateApp(Wish& wish) {
    if (settingsScreen_.updateIndex() >= appUpdates_.size()) return;
    const AppUpdate u = appUpdates_[settingsScreen_.updateIndex()];  // NOLINT: a copy, the list can be made again below
    checkRunning();
    if (updater_.working()) {
        settingsScreen_.setNote(tr("One at a time: wait until this is done."));
        return;
    }
    if (running_ && runningKey_ == nroKey(u.path)) {
        settingsScreen_.setNote(trf("Close {0} first.", runningName_));
        return;
    }
    if (!updater_.needsStore(u.path)) {
        updater_.updateApp(u);
        if (!updater_.error().empty()) settingsScreen_.setNote(updater_.error());
        showUpdates();
        return;
    }
    const auto& all = library_.catalog();
    const auto store = std::find_if(all.begin(), all.end(), [](const AppEntry& e) { return e.kind == AppEntry::Kind::Homebrew && entryKey(e).ends_with("/appstore.nro"); });
    if (store != all.end()) wish.app = *store, wish.options = options_.get(entryKey(*store));
    else settingsScreen_.setNote(tr("The HB App Store is not on the SD card."));
}

void App::sound(Sound s) {
    if (s != Sound::None && settings_.sounds) p_.playSound(s, settings_.soundStyle, soundGain(settings_.soundVolume));
}

// The page gets the input. What it did with it is what there is to hear.
void App::onInput(Wish& wish) {
    if (in_.touchBegan) tap_ = true, tapX_ = in_.tx, tapY_ = in_.ty;
    if (std::abs(in_.tx - tapX_) > 14 || std::abs(in_.ty - tapY_) > 14) tap_ = false;
    const Screen before = screen_;
    const bool dirtyBefore = std::exchange(dirty_, false), unlocking = lock_.unlocking();
    const int style = settings_.soundStyle;
    onPage(wish);
    SoundMoment m;
    m.reacted = dirty_;
    dirty_ = dirty_ || dirtyBefore;
    const int quick = quick_.takeFlip(), settings = settingsScreen_.takeFlip();
    if (before == Screen::Lock) {
        const bool now = screen_ != Screen::Lock || lock_.unlocking();
        if (now && !unlocking) sound(Sound::Unlock);
        return;
    }
    if (wish.app || wish.again || screen_ == Screen::Lock) return;  // a start has its own
    if (settings_.soundStyle != style) return sound(Sound::Unlock);  // the other one, to hear what it is like
    m.down = in_.down;
    m.tapped = in_.touchEnded && tap_;
    m.closed = screen_ != before && (screen_ == Screen::Home || (in_.down & BtnB));
    m.opened = screen_ != before && !m.closed;
    m.flipped = quick >= 0 ? quick : settings;
    sound(soundGate_.pass(soundOf(m), p_.nowMs()));
}

// Each of these gives a page the input, and does what the page asks for.
void App::onPage(Wish& wish) {
    switch (screen_) {
        case Screen::Home: onHome(wish); break;
        case Screen::Shots: onShots(); break;
        case Screen::Arrange: onArrange(); break;
        case Screen::Apps: onApps(wish); break;
        case Screen::Quick: onQuick(); break;
        case Screen::Lock: onLock(); break;
        case Screen::Phone: onPhone(); break;
        case Screen::Install: onInstall(); break;
        case Screen::Transfer: onTransfer(); break;
        case Screen::Delete:
            if (const auto action = delete_.handle(in_); action != DeleteScreen::Action::None) {
                dirty_ = true;
                if (action == DeleteScreen::Action::Done) screen_ = Screen::Home;
            }
            break;
        case Screen::Play: onPlay(wish); break;
        case Screen::Setup: onSetup(); break;
        case Screen::Tour: onTour(); break;
        case Screen::Settings: onSettings(wish); break;
        case Screen::Look: onLook(); break;
        case Screen::Details: onDetails(wish); break;
    }
}

void App::onHome(Wish& wish) {
    using A = HomeScreen::Action;
    const A action = home_.handle(in_, p_.nowMs());
    switch (action) {
        case A::Arrange:
            openArrange();
            dirty_ = true;
            break;
        case A::Search:
            openApps(false);
            apps_.startSearch();
            dirty_ = true;
            break;
        case A::Settings:
        case A::Storage:
        case A::Internet:
            openSettings(action == A::Settings ? SettingsScreen::Tab::Look : action == A::Storage ? SettingsScreen::Tab::Storage : SettingsScreen::Tab::Internet);
            dirty_ = true;
            break;
        case A::Transfer:
            openTransfer();
            break;
        case A::PlayTime:
            openPlay(false);
            dirty_ = true;
            break;
        case A::Screenshots:
            openAlbum();
            dirty_ = true;
            break;
        case A::MoveToGroup:
            if (const AppEntry* e = home_.target()) moveToGroupOf(AppEntry(*e));
            dirty_ = true;
            break;
        case A::TogglePin:
            if (const AppEntry* e = home_.target()) togglePin(AppEntry(*e));
            dirty_ = true;
            break;
        case A::AllApps:
            openApps(false);
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::Launch:
            if (const AppEntry* e = home_.target()) {
                wish.app = *e;
                wish.options = options_.get(entryKey(*e));
            }
            break;
        case A::Details:
            if (const AppEntry* e = home_.target()) openDetails(*e);
            dirty_ = true;
            break;
        case A::Look:
            if (const AppEntry* e = home_.target()) openLook(*e);
            dirty_ = true;
            break;
        case A::Delete:
            if (const AppEntry* e = home_.target()) openDelete(AppEntry(*e));
            dirty_ = true;
            break;
        case A::Manage:
            if (const AppEntry* e = home_.target()) {
                const uint64_t id = e->appId;
                openSettings(SettingsScreen::Tab::Storage);
                settingsScreen_.openGame(id);
            }
            dirty_ = true;
            break;
        case A::CloseApp:
            closeRunning();
            dirty_ = true;
            break;
        case A::Users:
            home_.openUsers(console().users(), p_.userId(), p_.nowMs());
            dirty_ = true;
            break;
        case A::SwitchUser:
            if (p_.setUser(home_.pickedUser().id)) home_.setUser(p_.userName(), start_.system.appletMode);
            else home_.setStatus(tr("The user could not be changed."), true);
            dirty_ = true;
            break;
        case A::Quick:
            playTimes_.hold(true);  // it would keep the console busy
            quick_.setSystemStatus(sys_);
            checkRunning();
            quick_.open(settings_, p_.nowMs());
            screen_ = Screen::Quick;
            dirty_ = true;
            break;
        case A::None: break;
    }
}

void App::onShots() {
    using A = ScreenshotsScreen::Action;
    const A action = shots_.handle(in_, p_.nowMs());
    if (action == A::Back) screen_ = shotsFrom_;
    if (action == A::Phone) openPhone(PhoneFor::Shots);
    if (action == A::Background) {
        std::string data;
        const Shot* s = shots_.shown();
        const bool ok = s && fs::readFile(s->path, data) && setBackground("screenshot-" + s->stamp + ".jpg", data);
        shots_.setNote(ok ? tr("It is your background now.") : tr("Could not save it."));
    }
    if (action != A::None) dirty_ = true;
}

void App::onArrange() {
    using A = ArrangeScreen::Action;
    const A action = arrange_.handle(in_, p_.nowMs());
    if (action != A::None) dirty_ = true;
    if (arrange_.order() != settings_.tileOrder) {
        settings_.tileOrder = arrange_.order();
        if (!saveAppSettings(settings_)) LOG("config: could not save settings.json");
        home_.setSettings(settings_);
    }
    if (action == A::Changed) {
        layout_ = arrange_.layout();
        layoutChanged();
    }
    if (action == A::Back) {
        if (const AppEntry* e = arrange_.selected()) home_.select(*e);
        screen_ = Screen::Home;
    }
    if (action == A::AddApps) {
        addTo_ = arrange_.addTo();
        apps_.setAddTo(addTo_);
        openApps(true);
    }
}

void App::onApps(Wish& wish) {
    using A = AppsScreen::Action;
    switch (apps_.handle(in_, p_.nowMs())) {
        case A::Back:
            if (const AppEntry* e = apps_.selected()) home_.select(*e);
            screen_ = appsFrom_;
            if (screen_ == Screen::Arrange) arrange_.open(layout_, library_.catalog(), apps_.selected());
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::Launch:
            if (const AppEntry* e = apps_.selected()) {
                wish.app = *e;
                wish.options = options_.get(entryKey(*e));
            }
            break;
        case A::Details:
            if (const AppEntry* e = apps_.selected()) openDetails(*e);
            dirty_ = true;
            break;
        case A::TogglePin:
            if (const AppEntry* e = apps_.selected()) {
                if (appsFrom_ == Screen::Arrange && !addTo_.empty() && !apps_.added(*e)) toGroup(AppEntry(*e), findGroup(layout_, addTo_), addTo_);
                else togglePin(AppEntry(*e));
            }
            dirty_ = true;
            break;
        case A::None: break;
    }
}

void App::onQuick() {
    using A = QuickPanel::Action;
    switch (quick_.handle(in_, p_.nowMs())) {
        case A::Close:
            screen_ = Screen::Home;
            dirty_ = true;
            break;
        case A::OpenSettings:
            openSettings(SettingsScreen::Tab::Look);
            dirty_ = true;
            break;
        case A::SettingsChanged:
            applySettings(quick_.settings());
            dirty_ = true;
            break;
        case A::NetworkChanged:
            poller_.refresh();
            dirty_ = true;
            break;
        case A::CloseApp:
            closeRunning();
            screen_ = Screen::Home;
            dirty_ = true;
            break;
        case A::Sleep:
            askSleep();
            dirty_ = true;
            break;
        case A::Screenshots:
            openAlbum();
            dirty_ = true;
            break;
        case A::Transfer:
            openTransfer();
            break;
        case A::OpenMusic:
            openSettings(SettingsScreen::Tab::Launcher);
            settingsScreen_.openMusic();
            dirty_ = true;
            break;
        case A::MusicPlay:
            toggleMusic();
            dirty_ = true;
            break;
        case A::MusicNext:
            nextSong();
            dirty_ = true;
            break;
        case A::Install:
            if (link_.copying()) {
                home_.setStatus(tr("A file is being copied over USB. Wait for it first."), true);
                screen_ = Screen::Home;
            } else {
                link_.set(false);  // the installer may want the port; it comes back afterwards
                showLink();
                install_.open();
                screen_ = Screen::Install;
            }
            dirty_ = true;
            break;
        case A::Controllers:
            p_.showControllers();
            quick_.readAgain();
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::None: break;
    }
}

void App::onLock() {
    using A = LockScreen::Action;
    switch (lock_.handle(in_, p_.nowMs())) {
        case A::Unlocked:
            settings_.unlockedBoot = start_.bootTime;
            settings_.unlockedAfter = int64_t(p_.nowMs() / 1000);
            if (settings_.lockScreen && !saveAppSettings(settings_)) LOG("config: could not save settings.json");
            screen_ = page_ = lockFrom_;  // it was already visible below: no entrance
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::None: break;
    }
}

void App::onPhone() {
    const auto action = phone_.handle(in_);
    if (action != PhoneScreen::Action::None) dirty_ = true;
    if (action == PhoneScreen::Action::Done) {
        if (phoneFor_ == PhoneFor::Files && share_.busy() && !std::exchange(shareStop_, true)) return phone_.setNote(kStopShare);
        if (phoneFor_ == PhoneFor::Files || (phoneFor_ == PhoneFor::Shots && shotsFrom_ == Screen::Transfer)) return openTransfer();
        if (phoneFor_ == PhoneFor::Shots) shots_.reopen(), screen_ = Screen::Shots;
        else if (phoneFor_ == PhoneFor::Art) lookScreen_.reopen(), screen_ = Screen::Look;
        else screen_ = Screen::Settings;
    }
}

void App::onTransfer() {
    using A = TransferScreen::Action;
    const A action = transfer_.handle(in_);
    if (action != A::None) dirty_ = true;
    if (action == A::Wifi) openPhone(PhoneFor::Files);
    if (action == A::Usb) toggleLink();
    if (action == A::Shots && !toPhone_) shotsToPhone();
    if (action == A::Done) screen_ = Screen::Home;
}

void App::openDelete(const AppEntry& e) {
    if (entryKey(e) == runningKey_) return home_.setStatus(trf("Close {0} first.", e.name), true);
    if (link_.copying()) return home_.setStatus(tr("A file is being copied over USB. Wait for it first."), true);
    delete_.open(e);
    screen_ = Screen::Delete;
}

void App::pollDelete() {
    bool finished = false, ok = false;
    std::string text;
    if (delete_.poll(finished, text, ok) != DeleteScreen::Action::None && screen_ == Screen::Delete) dirty_ = true;
    if (!finished) return;
    library_.rescan();
    home_.setStatus(text, !ok);
    if (screen_ == Screen::Delete) screen_ = Screen::Home;
    dirty_ = true;
}

void App::onInstall() {
    const auto action = install_.handle(in_);
    if (action != InstallScreen::Action::None) dirty_ = true;
    if (action == InstallScreen::Action::Done) screen_ = Screen::Home;
}

void App::onPlay(Wish& wish) {
    using A = PlayScreen::Action;
    const A action = play_.handle(in_);
    if (action != A::None) dirty_ = true;
    if (action == A::Back) screen_ = Screen::Home;
    if (action == A::SwitchUser) return showPlay(true);
    if (const AppEntry* e = play_.selected()) {
        if (action == A::Start) wish.app = *e, wish.options = options_.get(entryKey(*e));
        if (action == A::Details) openDetails(AppEntry(*e));
        if (action == A::Reset) resetPlay(entryKey(*e));
    }
}

void App::onSetup() {
    using A = SetupScreen::Action;
    if (setup_.first() && musicKey()) return;
    switch (setup_.handle(in_)) {
        case A::StyleChanged: {
            AppSettings s = settings_;
            s.style = setup_.style();
            applySettings(s);
            dirty_ = true;
            break;
        }
        case A::KeySaved:
            keySaved();
            dirty_ = true;
            break;
        case A::Done:
            if (setup_.first()) applySettings(settings_);  // saved, also when nothing was changed
            screen_ = setup_.first() ? Screen::Home : Screen::Settings;
            if (setup_.first() && setup_.wantsTour()) openTour(false);
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::None: break;
    }
}

void App::onTour() {
    using A = TourScreen::Action;
    if (tour_.musicKey() && musicKey()) return;
    const A action = tour_.handle(in_);
    if (action == A::None) return;
    dirty_ = true;
    if (action == A::Moved) tourMoved();
    if (action == A::Done) screen_ = Screen::Home;
    if (action == A::Skipped) screen_ = Screen::Settings;
}

void App::onSettings(Wish& wish) {
    using A = SettingsScreen::Action;
    switch (settingsScreen_.handle(in_, p_.nowMs())) {
        case A::Back:
            screen_ = settingsFrom_;
            dirty_ = true;
            break;
        case A::SettingsChanged: {
            const int music = settings_.music;
            applySettings(settingsScreen_.settings());
            if (settings_.music > music && running_) settingsScreen_.setNote(tr("It plays once the open game is closed."));
            dirty_ = true;
            break;
        }
        case A::UsbPc:
            toggleLink();
            dirty_ = true;
            break;
        case A::LookForUpdates:
            lookForUpdates();
            showUpdates();
            dirty_ = true;
            break;
        case A::Update:
            if (link_.copying()) settingsScreen_.setNote(tr("A file is being copied over USB. Wait for it first."));
            else updater_.download();
            if (!updater_.error().empty()) settingsScreen_.setNote(updater_.error());
            showUpdates();
            dirty_ = true;
            break;
        case A::Relaunch: {
            std::string error;
            checkRunning();
            if (isHome_ && running_) settingsScreen_.setNote(trf("Close {0} first.", runningName_));
            else if (link_.copying()) settingsScreen_.setNote(tr("A file is being copied over USB. Wait for it first."));
            else if (isHome_ || p_.launchNro(Updater::kOwnFile, "", error)) wish.again = true;  // the loader opens the HOME menu again by itself
            else settingsScreen_.setNote(error + tr(" Close and open HeliumNX instead."));
            dirty_ = true;
            break;
        }
        case A::UpdateApp:
            updateApp(wish);
            dirty_ = true;
            break;
        case A::Shots:
            openShots();
            dirty_ = true;
            break;
        case A::Phone:
            openPhone(PhoneFor::Background);
            dirty_ = true;
            break;
        case A::PhoneLock:
            openPhone(PhoneFor::Lock);
            dirty_ = true;
            break;
        case A::PhoneMusic:
            openPhone(PhoneFor::Music);
            dirty_ = true;
            break;
        case A::Report:
            openPhone(PhoneFor::Report);
            dirty_ = true;
            break;
        case A::Tour:
            openTour(true);
            dirty_ = true;
            break;
        case A::ArtKey:
            setup_.openKey();
            screen_ = Screen::Setup;
            dirty_ = true;
            break;
        case A::ArtAgain:
            art_.refresh("");
            dirty_ = true;
            break;
        case A::Restored:
            reloadAll();
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::None: break;
    }
}

void App::onLook() {
    using A = LookScreen::Action;
    switch (lookScreen_.handle(in_)) {
        case A::Back:
            screen_ = lookFrom_;
            dirty_ = true;
            break;
        case A::Phone:
            openPhone(PhoneFor::Art);
            dirty_ = true;
            break;
        case A::Refresh:
            art_.refresh(entryKey(lookScreen_.entry()));
            dirty_ = true;
            break;
        case A::Changed:
            saveLook();
            dirty_ = true;
            break;
        case A::Game:
            gamePicked();
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::None: break;
    }
}

void App::onDetails(Wish& wish) {
    using A = DetailsScreen::Action;
    switch (details_.handle(in_, p_.nowMs())) {
        case A::Back:
            if (detailsFrom_ == Screen::Play) openPlay(true);
            screen_ = detailsFrom_;
            dirty_ = true;
            break;
        case A::Redraw: dirty_ = true; break;
        case A::Launch:
            wish.app = details_.entry();
            wish.options = details_.options();
            break;
        case A::LaunchOnce:
            wish.app = details_.entry();
            wish.options = details_.onceOptions();
            wish.once = true;
            break;
        case A::DeleteForwarder:
            deleteForwarder(details_.forwarder());
            dirty_ = true;
            break;
        case A::TogglePin:
            togglePin(details_.entry());
            details_.setPinned(isPinned(layout_, details_.entry()));
            dirty_ = true;
            break;
        case A::Look:
            openLook(details_.entry());
            dirty_ = true;
            break;
        case A::Rename:
            rename(details_.entry(), details_.newName());
            dirty_ = true;
            break;
        case A::ToggleHidden: {
            AppLook& l = looks_.items[entryKey(details_.entry())];
            l.hidden = !l.hidden;
            details_.setHidden(l.hidden);
            if (!saveLooks(looks_)) details_.setStatus(tr("Could not save it."), true);
            apps_.setEntries(library_.catalog());  // the list without (or with) it
            dirty_ = true;
            break;
        }
        case A::OptionsChanged:
            options_.set(entryKey(details_.entry()), details_.options());
            if (!saveOptions(options_)) details_.setStatus(tr("Could not save the options."), true);
            else LOG("config: options saved for %s", entryKey(details_.entry()).c_str());
            dirty_ = true;
            break;
        case A::None: break;
    }
}

}  // namespace ltnx
