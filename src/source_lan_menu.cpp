// NEW (not in the 2001 game): see include/sgn/source_lan_menu.hpp.
#include "sgn/source_lan_menu.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/lan_session.hpp"
#include "sgn/retail_frontend_language.hpp"
#include "sgn/race_session.hpp"
#include "sgn/frontend_page_words.hpp"
#include <bit>
#include <cstring>
#include <string>
#include <vector>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using sgn::retail::frontend_page_words::page_pool;
using sgn::retail::frontend_page_words::page_word;
using sgn::retail::frontend_page_words::set_page_word;
using sgn::retail::frontend_page_words::source_word;
std::u8string_view lan_string(FrontendState &f, unsigned index)
{
    return host_graphics_menu::lan_text(host_graphics_menu::language_for_flag(source_word(f, 0x5e37b8)), index);
}
W at(float y)
{
    return std::bit_cast<W>(y);
}
std::u8string upper(const std::string &text)
{
    std::u8string out;
    for (const char c : text)
        out.push_back(static_cast<char8_t>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    return out;
}
constexpr W white = 0xffffffff, soft = 0xffc8c8ff, grey = 0xff9090a0, red = 0xffff8080, green = 0xff80ff80;
using Buffer = std::array<std::uint8_t, 96>;
void text_line(FrontendState &f, Buffer &buffer, float y, std::u8string_view text, W color, float scale = 1.0f,
               float x = 320.0f)
{
    queue_frontend_text_438990(f.source, 12, 0, std::bit_cast<W>(x), at(y), 4,
                               host_graphics_menu::Latin1Text(buffer).append(text).finish(), std::bit_cast<W>(scale),
                               color, 3, 0);
}
std::u8string u8(const std::string &text)
{
    return std::u8string(text.begin(), text.end());
}
// ---- The page's buttons: a MenuText (43C860/43C980) on a host copy of the
// multiplayer page's descriptor 488168, with rows in the style of the Options
// rows (box style 1, no sprites) whose texts are host text slots 4..15.
constexpr W descriptor_words = 11, rows_offset = 0x40, row_capacity = 8;
constexpr W child_word = 0x14, layout_word = 0x18, name_page_word = 0x1c, shown_word = 0x20, kick_word = 0x24,
            page_bytes = 0x28;
constexpr W mode_id = 100, ready_id = 101, name_id = 102, player_id = 200, disabled_id = 0xffffffffu;
constexpr W kick_yes_id = 300, kick_no_id = 301;
std::string kick_name; // the player the confirmation names (owner thread)
constexpr W first_slot = 4;
W lan_rows()
{
    return FrontendSourceStorage::host_lan_rows_base + rows_offset;
}
struct Button
{
    W id{};
    std::u8string label, help;
    W color{soft};
};
void slot_text(FrontendState &f, W slot, std::u8string_view text)
{
    const auto bytes = std::span{f.source.host_texts}.subspan(slot * frontend_host_text_bytes, frontend_host_text_bytes);
    (void)host_graphics_menu::Latin1Text(bytes).append(text).finish();
}
// What the page shows now: its buttons, and a layout identity that changes
// when the MenuText has to be built again (another set or number of rows).
W buttons(FrontendState &f, W kick_index, std::vector<Button> &out)
{
    auto &lan = lan::session();
    const bool host = lan.role() == lan::Role::host;
    if (host || lan.connected())
    {
        if (!lan.lobby_open())
            return 0x400; // between races: no buttons
        if (host && kick_index != 0)
        {
            // The kick confirmation: KICK <name> or CANCEL.
            const auto &players = lan.players();
            const auto &p = players[kick_index];
            const auto name = p.initials.empty() ? upper(p.name) : u8(p.initials);
            out.push_back({kick_yes_id, std::u8string(lan_string(f, 24)) + name, std::u8string(lan_string(f, 27)), red});
            out.push_back({kick_no_id, std::u8string(lan_string(f, 25)), std::u8string(lan_string(f, 28))});
            return 0x500;
        }
        const auto mode = lan_string(f, lan.game_kind() == lan::tournament ? 12 : 11);
        out.push_back({host ? mode_id : disabled_id, std::u8string(lan_string(f, 18)) + std::u8string(mode),
                       std::u8string(lan_string(f, 20))});
        out.push_back({ready_id, std::u8string(lan_string(f, lan.ready_here() ? 13 : 14)),
                       std::u8string(lan_string(f, 21)), lan.ready_here() ? green : soft});
        out.push_back({name_id,
                       std::u8string(lan_string(f, 19)) + (lan.initials().empty() ? u8"---" : u8(lan.initials())),
                       std::u8string(lan_string(f, 22))});
        if (!host)
            return 0x300;
        // The host: every player as a button (its own disabled); ENTER kicks.
        const auto &players = lan.players();
        for (W i = 0; i < players.size(); ++i)
        {
            const auto &p = players[i];
            const auto name = p.initials.empty() ? upper(p.name) : u8(p.initials) + u8" - " + upper(p.name);
            out.push_back({i == 0 ? disabled_id : player_id + i,
                           name + u8"   " + std::u8string(lan_string(f, p.ready ? 13 : 14)),
                           std::u8string(lan_string(f, 27)), p.ready ? green : soft});
        }
        return 0x3100 | W(players.size());
    }
    if (lan.joining())
        return 0x200;
    const auto &hosts = lan.hosts();
    for (W i = 0; i < hosts.size() && i < row_capacity; ++i)
        out.push_back({i,
                       upper(hosts[i].name) + u8"   " + u8(std::to_string(hosts[i].players)) + u8"/" +
                           u8(std::to_string(lan::max_players)),
                       u8"IP " + u8(hosts[i].address)});
    return 0x100 | W(out.size());
}
void write_buttons(FrontendState &f, const std::vector<Button> &list)
{
    const auto rows = lan_rows();
    for (W k = 0; k < row_capacity + 1u; ++k)
    {
        const auto row = rows + k * 32u;
        if (k >= list.size())
        {
            for (W i = 0; i < 8; ++i)
                source_word(f, row + i * 4u) = 0; // the terminator (text 0)
            continue;
        }
        const auto &b = list[k];
        slot_text(f, first_slot + 2u * k, b.label);
        slot_text(f, first_slot + 2u * k + 1u, b.help);
        const std::array<W, 8> words{b.id, b.color, 0xffffffffu, frontend_host_text_first + first_slot + 2u * k,
                                     frontend_host_text_first + first_slot + 2u * k + 1u, 1u, 0u, 0u};
        for (W i = 0; i < 8; ++i)
            source_word(f, row + i * 4u) = words[i];
    }
}
// Builds the buttons again when the layout changed (keeping the selected row),
// otherwise only rewrites their texts and colours, which 43C980 reads each frame.
void sync_buttons(FrontendState &f, W page, SourceNavigationPageServices &pages, SourceMainPageServices &calls)
{
    // A kick confirmation ends when its player is no longer the one it names.
    if (const auto index = page_word(f, page, kick_word);
        index != 0 && (index >= lan::session().players().size() || lan::session().players()[index].name != kick_name ||
                       !lan::session().lobby_open()))
        set_page_word(f, page, kick_word, 0);
    std::vector<Button> list;
    const auto layout = buttons(f, page_word(f, page, kick_word), list);
    write_buttons(f, list);
    if (layout == page_word(f, page, layout_word))
        return;
    auto child = page_word(f, page, child_word);
    W selected = 0;
    if (child != 0)
    {
        selected = calls.menu_text_event(f, child, 27, 0);
        release_frontend_page_object_43d4c0(page_pool(f), child);
        set_page_word(f, page, child_word, 0);
    }
    set_page_word(f, page, layout_word, layout);
    if (list.empty())
        return;
    const auto descriptor = FrontendSourceStorage::host_lan_rows_base;
    for (W i = 0; i < descriptor_words; ++i)
        source_word(f, descriptor + i * 4u) = source_word(f, 0x488168u + i * 4u);
    source_word(f, descriptor + 0x24u) = 300; // positive: one fixed width, as the Options rows
    source_word(f, descriptor + 0x28u) = lan_rows();
    child = allocate_frontend_page_object_43d470(page_pool(f), 0xc8);
    for (W offset = 0; offset < 0xc8u; offset += 4u)
        set_page_word(f, child, offset, 0);
    set_page_word(f, child, 12, source_word(f, 0x4794e8));
    set_page_word(f, child, 16, source_word(f, 0x4794ec));
    set_page_word(f, child, 4, 41);
    set_page_word(f, child, 0, 0x488390); // the PE "MenuText" name
    if (initialize_frontend_menu_text_43c860(f, child, descriptor, pages) == 0)
        throw FormatError("43C860 rejected the LAN page buttons");
    set_page_word(f, page, child_word, child);
    pages.page_event(f, child, 24, 0); // as 454289/454294
    pages.page_event(f, child, 22, 0);
    if (layout == 0x500)
        selected = 1; // the kick confirmation starts on CANCEL
    if (selected < list.size() && list[selected].id != disabled_id)
        select_frontend_menu_text_43c930(f, child, selected, pages);
    if (page_word(f, page, shown_word) != 0)
    {
        // The page already appeared: the new rows stand where 43C980 event 19
        // would slide them (+1C toward +20, rows from +24), without the slide or its sound.
        set_page_word(f, child, 0x1c, 0);
        set_page_word(f, child, 0x20, 0);
        for (W i = 0; i < list.size(); ++i)
            set_page_word(f, child, 0x24u + i * 4u, 0);
    }
}
// The text around the buttons.
void draw_texts(FrontendState &f, W page, Buffer &buffer)
{
    auto &lan = lan::session();
    const bool host = lan.role() == lan::Role::host;
    if (const auto index = page_word(f, page, kick_word); host && index != 0)
    {
        const auto &p = lan.players()[index];
        const auto name = p.initials.empty() ? upper(p.name) : u8(p.initials) + u8" - " + upper(p.name);
        text_line(f, buffer, 125, std::u8string(lan_string(f, 24)) + name + u8"?", white, 1.25f);
        return;
    }
    if (host || lan.connected())
    {
        const auto title = host ? upper(lan::Session::machine_name()) + u8"   " + u8(lan.local_address())
                                : upper(lan.host_name());
        text_line(f, buffer, 95, title, soft);
        // The players, under the buttons (the host has them as buttons in the
        // lobby): green when READY (or, while the TOURNAMENT cars are chosen,
        // once chosen), grey once gone.
        const auto &players = lan.players();
        if (host && lan.lobby_open())
        {
            if (players.size() < 2)
                text_line(f, buffer, 125, lan_string(f, 4), white);
            return;
        }
        const bool cars = !lan.lobby_open() && lan.car_choice_open();
        const float first = lan.lobby_open() ? 306.0f : 190.0f;
        for (unsigned i = 0; i < players.size(); ++i)
        {
            const auto &p = players[i];
            const auto name = p.initials.empty() ? upper(p.name) : u8(p.initials) + u8" - " + upper(p.name);
            const bool done = lan.lobby_open() ? p.ready : cars && p.car != 0;
            text_line(f, buffer, first + 22.0f * float(i), name, !p.present ? grey : done ? green : white);
        }
        if (cars)
            text_line(f, buffer, 140, lan_string(f, 23), white, 1.25f);
        else if (!lan.lobby_open())
            text_line(f, buffer, 140, lan_string(f, 6), white, 1.25f);
        else if (players.size() < 2)
            text_line(f, buffer, 125, lan_string(f, 4), white);
        return;
    }
    if (lan.joining())
    {
        text_line(f, buffer, 200, lan_string(f, 10), white, 1.25f);
        text_line(f, buffer, 240, upper(lan.host_name()), soft, 1.25f);
        return;
    }
    text_line(f, buffer, 100, lan_string(f, 5), white, 1.25f);
    if (lan.hosts().empty())
        text_line(f, buffer, 220, lan_string(f, 8), grey);
}
} // namespace
void refresh_lan_texts(FrontendState &f)
{
    for (unsigned i = 0; i < first_slot; ++i)
    {
        const auto slot = std::span{f.source.host_texts}.subspan(i * frontend_host_text_bytes, frontend_host_text_bytes);
        (void)host_graphics_menu::Latin1Text(slot).append(lan_string(f, i)).finish();
    }
}
void prepare_lan_multi_rows(FrontendState &f)
{
    refresh_lan_texts(f);
    auto &rows = f.source.host_multi_rows;
    rows.fill(0);
    // Rows 0 and 1: the original QUICK RACE and TOURNAMENT rows (488108).
    for (W i = 0; i < 16u; ++i)
        rows[i] = source_word(f, 0x488108u + i * 4u);
    const auto local_players = count_frontend_players_437100(f);
    if (local_players < 2u)
        rows[0] = rows[8] = 0xffffffffu; // 4531A0's disabled-row identity, as the main page
    // Rows 2 and 3: HOST LAN and JOIN LAN, with the QUICK RACE row's icons.
    const std::array<W, 8> host{2, 0xffc8c8ff, 0xffffffff, frontend_host_text_first, frontend_host_text_first + 1u,
                                1, rows[6], rows[7]};
    const std::array<W, 8> join{3, 0xffc8c8ff, 0xffffffff, frontend_host_text_first + 2u,
                                frontend_host_text_first + 3u, 1, rows[14], rows[15]};
    std::copy(host.begin(), host.end(), rows.begin() + 16);
    std::copy(join.begin(), join.end(), rows.begin() + 24);
    // rows[32..39] stay zero: the terminator row (text 0).
    source_word(f, 0x488168u + 0x28u) = FrontendSourceStorage::host_multi_rows_base;
}
std::uint32_t lan_player_slot(unsigned row, unsigned local_row, std::uint32_t local_slot) noexcept
{
    if (row == local_row)
        return local_slot;
    // The other players take the physical slots 1..4 this PC's player does not use, in row order.
    std::uint32_t slot = 0;
    for (unsigned r = 0; r <= row; ++r)
    {
        if (r == local_row)
            continue;
        do
            ++slot;
        while (slot == local_slot);
    }
    return slot;
}
std::uint32_t create_frontend_lan_wait_page(FrontendState &f, W key, SourceNavigationPageServices &pages,
                                           SourceMainPageServices &calls)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), page_bytes);
    for (W offset = 0; offset < page_bytes; offset += 4u)
        set_page_word(f, page, offset, 0);
    set_page_word(f, page, 4, 4);
    set_page_word(f, page, 12, lan_wait_page_close);
    set_page_word(f, page, 16, lan_wait_page_event);
    set_page_word(f, page, layout_word, 0xffffffffu);
    refresh_lan_texts(f);
    sync_buttons(f, page, pages, calls);
    set_page_word(f, page, 8, key);
    return page;
}
void destroy_frontend_lan_wait_page(FrontendState &f, W page)
{
    f.shared_platform()->require_owner_thread();
    if (const auto child = page_word(f, page, child_word))
        release_frontend_page_object_43d4c0(page_pool(f), child); // 43C970 is RET, as 4542A0
    set_page_word(f, page, child_word, 0);
}
std::uint32_t dispatch_frontend_lan_wait_page(FrontendState &f, W page, W event, SourcePageFactoryServices &factory,
                                              SourceNavigationPageServices &pages, CampaignScoreMusic &music,
                                              SourceMainPageServices &calls)
{
    f.shared_platform()->require_owner_thread();
    auto &lan = lan::session();
    const bool host = lan.role() == lan::Role::host;
    const auto child = [&] { return page_word(f, page, child_word); };
    const auto selected_id = [&]() -> W { return child() ? calls.menu_text_event(f, child(), 26, 0) : disabled_id; };
    switch (event)
    {
    case 1:
        lan.poll();
        if (page_word(f, page, name_page_word) != 0)
        {
            // Back from the name page (9): its initials, unless left with ESC (5E3A30).
            set_page_word(f, page, name_page_word, 0);
            if (source_word(f, 0x5e3a30) == 0)
            {
                const auto name = f.source.source_bytes(0x5e3a34, 4);
                std::string initials(reinterpret_cast<const char *>(name.data()), 3);
                initials.resize(std::strlen(initials.c_str()));
                lan.set_initials(initials);
            }
        }
        // The host goes on once everyone is READY or has chosen a car; a
        // joined PC when the host launches a race, asks for a car or has gone.
        if (host ? (lan.lobby_open() && lan.all_ready()) || (lan.car_choice_open() && lan.all_cars_chosen())
                 : lan.race_pending() || lan.car_choice_pending() || lan.host_left())
        {
            pages.feedback_440880(f, 3);
            (void)pop_frontend_page_43eef0(f, pages, music);
            return 0;
        }
        sync_buttons(f, page, pages, calls);
        break;
    case 3: {
        calls.background_4392b0(f, 188, 0);
        sync_buttons(f, page, pages, calls);
        Buffer buffer;
        draw_texts(f, page, buffer);
        text_line(f, buffer, 385, lan_string(f, 7), red);
        [[fallthrough]];
    }
    case 2:
    case 11:
    case 12:
    case 20:
        if (child())
            (void)calls.menu_text_event(f, child(), event, 0);
        break;
    case 13:
    case 14:
        if (host && selected_id() == mode_id)
        {
            lan.set_game_kind(lan.game_kind() == lan::tournament ? lan::quick_race : lan::tournament);
            calls.feedback_440890(f, event);
        }
        break;
    case 16: {
        const auto id = selected_id();
        if (id == disabled_id)
            break;
        calls.feedback_440890(f, event);
        if (id == mode_id)
            lan.set_game_kind(lan.game_kind() == lan::tournament ? lan::quick_race : lan::tournament);
        else if (id == ready_id)
            lan.set_ready(!lan.ready_here());
        else if (id == name_id)
        {
            // The original arcade name page (9), for this PC's player.
            source_word(f, 0x5e3798) = 0;
            source_word(f, 0x5ff4a0) = source_word(f, 0x5e37a4);
            set_page_word(f, page, name_page_word, 1);
            (void)push_frontend_page_43dfa0(f, 8, 9, factory, pages, music);
        }
        else if (id == kick_yes_id || id == kick_no_id)
        {
            if (id == kick_yes_id)
                (void)lan.kick(page_word(f, page, kick_word), kick_name);
            set_page_word(f, page, kick_word, 0);
            sync_buttons(f, page, pages, calls);
        }
        else if (host && id > player_id && id - player_id < lan.players().size())
        {
            // Ask first: the buttons become KICK <name> and CANCEL.
            kick_name = lan.players()[id - player_id].name;
            set_page_word(f, page, kick_word, id - player_id);
            sync_buttons(f, page, pages, calls);
        }
        else if (!host && !lan.connected() && !lan.joining() && id < lan.hosts().size())
            lan.join(id);
        break;
    }
    case 17:
        if (page_word(f, page, kick_word) != 0)
        {
            // ESC in the kick confirmation is CANCEL.
            set_page_word(f, page, kick_word, 0);
            calls.feedback_440890(f, event);
            sync_buttons(f, page, pages, calls);
            break;
        }
        lan.cancel();
        calls.feedback_440890(f, event);
        (void)pop_frontend_page_43eef0(f, pages, music);
        break;
    case 19:
        source_word(f, 0x5ff46c) = 1; // as the multiplayer page
        set_frontend_packed_word_43dd10(f.source, 0x114311);
        source_word(f, 0x5ff448) = 99;
        source_word(f, 0x5ff44c) = 0x3e99999a;
        source_word(f, 0x5ff450) = 0xbf000000;
        set_page_word(f, page, shown_word, 1);
        if (child())
            (void)calls.menu_text_event(f, child(), event, 0);
        break;
    default:
        break;
    }
    return 0;
}
} // namespace sgn::retail
