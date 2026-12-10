// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: CUSTOMIZATION: the bots made (bots.txt), making and changing one.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::botsPath() -> std::string
{
    return Installation::botsFile();
}

auto Launcher::readBots() -> std::vector<BotProfile>
{
    // (None: the installation's three, as it writes them; a start writes
    // bots.txt, but a read-only folder keeps none.)
    std::vector<BotProfile> list;
    const std::string text = platform::fileSystem().exists(botsPath())
                                 ? readSmallText(botsPath())
                                 : std::string(Installation::defaultBots());
    std::size_t start = 0;
    while (start < text.size() && list.size() < kMaxBots) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::vector<std::string> fields;
        std::size_t from = start;
        while (true) {
            const std::size_t tab = text.find('\t', from);
            if (tab == std::string::npos || tab >= end) {
                fields.push_back(trimmed(text.substr(from, end - from)));
                break;
            }
            fields.push_back(trimmed(text.substr(from, tab - from)));
            from = tab + 1;
        }
        BotProfile bot;
        bot.name = D_CleanName(fields[0]);
        int skill = 2;
        if (fields.size() > 1 && M_ParseInt(fields[1].c_str(), skill))
            bot.skill = std::clamp(skill, 0, 4);
        if (fields.size() > 2)
            bot.icon = fields[2];
        const bool taken = std::any_of(list.begin(), list.end(), [&](const BotProfile& b) {
            return strcasecmp(b.name.c_str(), bot.name.c_str()) == 0;
        });
        if (!bot.name.empty() && !taken)
            list.push_back(bot);
        start = end + 1;
    }
    return list;
}

auto Launcher::writeBots() const -> void
{
    std::string text;
    for (const BotProfile& bot : bots_)
        text += bot.name + "\t" + std::to_string(bot.skill) + "\t" + bot.icon + "\n";
    M_WriteFile(botsPath().c_str(), text.data(), static_cast<int>(text.size()));
}

auto Launcher::newBotName() const -> std::string
{
    auto taken = [this](const std::string& name) {
        return std::any_of(bots_.begin(), bots_.end(), [&](const BotProfile& b) {
            return strcasecmp(b.name.c_str(), name.c_str()) == 0;
        });
    };
    static const char* const kNames[] = {"BLAZE", "HAWK",  "VIPER", "RAVEN", "GHOST", "TITAN",
                                         "FANG",  "NOVA",  "BLADE", "STORM", "WOLF",  "REAPER",
                                         "COBRA", "SPIKE", "ONYX",  "HUNTER"};
    for (const char* name : kNames)
        if (!taken(name))
            return name;
    for (int n = 1;; ++n)
        if (!taken("BOT " + std::to_string(n)))
            return "BOT " + std::to_string(n);
}

auto Launcher::saveBot() -> void
{
    for (std::size_t i = 0; i < bots_.size(); ++i)
        if (static_cast<int>(i) != editingIndex_ &&
            strcasecmp(bots_[i].name.c_str(), editing_.name.c_str()) == 0) {
            editNote_ = "ANOTHER BOT IS CALLED " + editing_.name;
            return;
        }
    if (editingIndex_ >= 0 && editingIndex_ < static_cast<int>(bots_.size())) {
        bots_[static_cast<std::size_t>(editingIndex_)] = editing_;
        botRow_ = editingIndex_;
    } else {
        bots_.push_back(editing_);
        botRow_ = static_cast<int>(bots_.size()) - 1;
    }
    writeBots();
    sound("DSPISTOL");
    screen_ = Screen::Customize;
}

auto Launcher::deleteBot(int index) -> void
{
    bots_.erase(bots_.begin() + index);
    writeBots();
    for (int& bot : net_.bots)
        bot = bot == index + 1 ? 0 : bot > index + 1 ? bot - 1 : bot;
}

auto Launcher::drawCustomize(const Look& look) -> void
{
    const std::string heading = "CUSTOMIZATION";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const int right = SCREENWIDTH - 12 - kIconWidth - 6;
    drawText(look, 12, kListTop, "BOTS", look.gold);
    const std::string counted = std::to_string(bots_.size()) + " OF " + std::to_string(kMaxBots);
    drawText(look, right - textWidth(look, counted), kListTop, counted, look.grey);
    const int top = kListTop + kRowHeight;
    if (bots_.empty()) {
        drawText(look, 28, top, "NO BOTS YET", look.white);
        drawText(look, 28, top + kRowHeight,
                 button(PadGlyph::Triangle) + " MAKES ONE (A NAME, AN ICON, A SKILL)", look.grey);
    }
    const int count = static_cast<int>(bots_.size());
    const int shown = kVisibleRows - 1;
    const int first = std::clamp(botRow_ - shown + 2, 0, std::max(0, count - shown));
    for (int r = 0; r < shown && first + r < count; ++r) {
        const int i = first + r;
        const BotProfile& bot = bots_[static_cast<std::size_t>(i)];
        const int y = top + r * kRowHeight;
        const bool selected = i == botRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        const std::string skill = kBotSkills[std::clamp(bot.skill, 0, 4)];
        const int skillX = right - textWidth(look, skill);
        drawText(look, skillX, y, skill, selected ? look.white : look.grey);
        drawText(look, 28, y, fit(look, bot.name, skillX - 8 - 28),
                 selected ? look.white : nullptr);
    }
    if (botRow_ < count)
        if (const auto* preview = iconPreview(look, bots_[static_cast<std::size_t>(botRow_)].icon))
            drawPatch(*preview, SCREENWIDTH - 12 - kIconWidth, kListTop - 2, nullptr);
    std::string note = bots_.size() >= kMaxBots ? "AS MANY BOTS AS THERE CAN BE"
                                                : "FOR HOST A GAME (SAVED IN BOTS.TXT)";
    if (deleteArmed_ >= 0 && deleteArmed_ < count)
        note = button(PadGlyph::Square) + " AGAIN DELETES " +
               bots_[static_cast<std::size_t>(deleteArmed_)].name;
    drawFooter(look, {note,
                      deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                      {{PadGlyph::Triangle, bots_.size() < kMaxBots ? "NEW BOT" : ""},
                       {PadGlyph::Square, count ? "DELETE" : ""},
                       {V_ConfirmButton(), count ? "EDIT" : ""},
                       {V_BackButton(), "BACK"}}});
}

auto Launcher::drawBotEdit(const Look& look) -> void
{
    const std::string heading = editingIndex_ < 0 ? "NEW BOT" : "EDIT BOT";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const int right = SCREENWIDTH - 12 - kIconWidth - 6;
    static const char* const kLabels[kEditRows] = {"NAME", "ICON", "SKILL", "SAVE"};
    for (int i = 0; i < kEditRows; ++i) {
        const int y = kListTop + i * kRowHeight;
        const bool selected = i == editRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, kLabels[i], selected ? look.white : nullptr);
        const int room = right - 28 - textWidth(look, kLabels[i]) - 12;
        if (i == kEditName) {
            const std::string name = fit(look, editing_.name, room - 14);
            drawText(look, right - 10 - textWidth(look, name), y, name,
                     selected ? look.white : look.grey);
            drawPencil(look, right - 9, y);
        } else if (i == kEditIcon || i == kEditSkill) {
            const std::string value = fit(
                look,
                "< " +
                    (i == kEditIcon ? iconName(look, editing_.icon)
                                    : std::string(kBotSkills[std::clamp(editing_.skill, 0, 4)])) +
                    " >",
                room);
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        }
    }
    if (const auto* preview = iconPreview(look, editing_.icon))
        drawPatch(*preview, SCREENWIDTH - 12 - kIconWidth, kListTop - 2, nullptr);
    static const char* const kNotes[kEditRows] = {"THE OTHERS SEE IT",
                                                  "A PNG FROM ICONS/, SHOWN IN GAMES",
                                                  "UNLESS HOST A GAME'S BOT SKILL SETS ONE", ""};
    const bool changes = editRow_ == kEditIcon || editRow_ == kEditSkill;
    drawFooter(look, {editNote_.empty() ? std::string(kNotes[editRow_]) : editNote_,
                      editNote_.empty() ? Tone::Grey : Tone::Gold,
                      {{PadGlyph::LeftRight, changes ? "CHANGE" : ""},
                       {V_ConfirmButton(), editRow_ == kEditName   ? "EDIT"
                                           : editRow_ == kEditSave ? "SAVE"
                                                                   : ""},
                       {V_BackButton(), "BACK"}}});
}

} // namespace engine::launcher
