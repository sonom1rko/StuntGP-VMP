#include "sgn/source_multiplayer_scores.hpp"
#include <algorithm>
#include "sgn/source_multiplayer_pages.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/source_script_path_formatter.hpp"
#include "sgn/retail_frontend_clip.hpp"
#include "sgn/retail_frontend_language.hpp"
#include "sgn/retail_persistence.hpp"
#include "sgn/race_session.hpp"
#include "sgn/race_session_platform.hpp"
#include "sgn/bit_reinterpret.hpp"
#include "sgn/frontend_page_words.hpp"
#include <array>
#include <bit>
#include <cmath>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using sgn::bit_reinterpret::as_float;
using sgn::retail::frontend_page_words::page_pool;
using sgn::retail::frontend_page_words::page_word;
using sgn::retail::frontend_page_words::set_page_word;
W read(FrontendState &f, W address)
{
    return persistence_word(f.source.source_bytes(address, 4), 0);
}
void put(FrontendState &f, W address, W value)
{
    persistence_word(f.source.source_bytes(address, 4), 0, value);
}
std::int32_t as_signed(W value)
{
    return std::bit_cast<std::int32_t>(value);
}
W f32(double value)
{
    return std::bit_cast<W>(vehicle_f32(value));
}
void clear(FrontendState &f, W object, W size)
{
    for (W offset = 0; offset < size; offset += 4u)
        set_page_word(f, object, offset, 0);
}
void appearance(FrontendState &f, W background)
{
    put(f, 0x5ff46c, 1); // 4400A0
    set_frontend_packed_word_43dd10(f.source, 0x114311);
    put(f, 0x5ff448, background); // 43DD40
    put(f, 0x5ff44c, 0x3e99999a);
    put(f, 0x5ff450, 0xbf000000);
}
W blink_43dd60(FrontendState &f)
{
    return read(f, 0x5ff45c);
}
bool blocked_43dd70(FrontendState &f)
{
    const auto blocked = read(f, 0x5ff464) != 0;
    put(f, 0x5ff460, 0);
    return blocked;
}
W input_kind_437090(FrontendState &f, W player)
{
    if (player < 1u || player > 4u)
        throw FormatError("multiplayer page reached input outside its four physical records");
    const auto slot = player - 1u;
    if (f.world().menu_input.raw_words[slot].word_0 == 0)
        return 0;
    const auto kind = f.world().source_input.physical[slot].activity_kind;
    return kind - 1u <= 4u ? kind : 0u;
}
W feedback_kind_437010(FrontendState &f, W player)
{
    if (input_kind_437090(f, player) == 0)
        return 0;
    const auto mode = f.world().source_input.physical[player - 1u].feedback_mode; // 45ED60
    return mode == 1u || mode == 2u ? mode : 0u;
}
bool edge_436fd0(FrontendState &f, W player, W button)
{
    const auto address = 0x5da2e8u + player * 24u + button;
    if (f.source.source_bytes(address, 1)[0] == 0)
        return false;
    return f.source.source_bytes(address + 8u, 1)[0] == 0;
}
std::span<const std::uint8_t> language(FrontendState &f, W id)
{
    return resolve_frontend_language_text(f.source.language_strings(),
                                          frontend_language_text_441170(f.source.language_strings(), id));
}
void label_438be0(FrontendState &f, W layer, W style, W x, W y, W id, W scale, W color, W flags)
{
    queue_frontend_text_438990(f.source, layer, 1, x, y, style, language(f, id), scale, color, flags, 0);
}
void raw_text(FrontendState &f, W x, W y, W address, W color, W flags, W advance)
{
    if (advance != 0)
        f.world().ui.fonts.metrics().digit_advance_bits = advance; // 438A20 -> 4291A0
    queue_frontend_text_438990(f.source, 12, 0, x, y, 4, f.source.source_bytes(address, 64), 0x3fa00000, color, flags,
                               advance);
}
template <std::size_t N>
void format_46280c(FrontendState &f, std::span<const std::uint8_t> format, const std::array<W, N> &arguments,
                   W destination, W return_site)
{
    const auto platform = f.shared_platform();
    SourceScriptPathCall call;
    (void)format_save_ui_46280c(platform->state().boot_config, platform->source_application_literals(), format,
                                arguments, f.source.source_bytes(destination, 64), return_site, call);
}
void footer_439340(FrontendState &f, W id, SourceTitlePageServices &draw)
{
    draw.text_438ff0(f, 2, 4,
                     {0x43a00000, 0x43d20000, id, 0x3fa00000, 0xffffffff, 4, 0, 0x3f800000, 0x41, 0xfffffe70, 0});
}
W menu_child(FrontendState &f, W name, W descriptor, SourceNavigationPageServices &pages)
{
    const auto child = allocate_frontend_page_object_43d470(page_pool(f), 0xc8);
    clear(f, child, 0xc8);
    set_page_word(f, child, 12, read(f, 0x4794e8));
    set_page_word(f, child, 16, read(f, 0x4794ec));
    set_page_word(f, child, 4, 41);
    set_page_word(f, child, 0, name);
    set_page_word(f, child, 8, 0);
    if (initialize_frontend_menu_text_43c860(f, child, descriptor, pages) != 0)
        return child;
    release_frontend_page_object_43d4c0(page_pool(f), child);
    return 0;
}
void close_child(FrontendState &f, W child)
{
    if (page_word(f, child, 12) != 0x43c970u)
        throw FormatError("multiplayer page reached an unreconstructed MenuText close identity");
    release_frontend_page_object_43d4c0(page_pool(f), child); // 43C970 is RET; caller frees
}

// ---- Join24 (456010). Object 0x5C: +14 delay, +18 warning, +1C countdown,
// +24/+38 connected inputs (two copies), +4C joined inputs.
void refresh_inputs_456070(FrontendState &f, W page)
{
    for (W player = 1; player < 5u; ++player)
    {
        const auto connected = input_kind_437090(f, player) != 0 ? 1u : 0u;
        set_page_word(f, page, 0x24u + (player - 1u) * 4u, connected);
        set_page_word(f, page, 0x38u + (player - 1u) * 4u, connected);
    }
}
W joined_count_456650(FrontendState &f, W page)
{
    W count = 0;
    for (W i = 0; i < 4u; ++i)
        if (page_word(f, page, 0x4cu + i * 4u) != 0)
            ++count;
    return count;
}
void set_joined(FrontendState &f, W page, W player, bool joined, SourceNavigationPageServices &pages)
{
    pages.feedback_440880(f, joined ? 3u : 2u); // 4565A0 / 4565D0
    set_page_word(f, page, 0x48u + player * 4u, joined ? 1u : 0u);
    refresh_inputs_456070(f, page);
}
bool any_select_456600(FrontendState &f, W player)
{
    return edge_436fd0(f, player, 3) || edge_436fd0(f, player, 4) || edge_436fd0(f, player, 1) ||
           edge_436fd0(f, player, 2);
}
void update_joins_4564b0(FrontendState &f, W page, SourceNavigationPageServices &pages)
{
    refresh_inputs_456070(f, page);
    for (W player = 1; player < 5u; ++player)
    {
        const auto joined = 0x4cu + (player - 1u) * 4u;
        if (page_word(f, page, joined - 0x14u) == 0 || page_word(f, page, joined - 0x28u) == 0 ||
            input_kind_437090(f, player) == 0)
        {
            if (page_word(f, page, joined) != 0)
                set_joined(f, page, player, false, pages);
            continue;
        }
        if (edge_436fd0(f, player, 5) || edge_436fd0(f, player, 6))
        {
            if (!blocked_43dd70(f))
                set_joined(f, page, player, page_word(f, page, joined) == 0, pages);
            continue;
        }
        if (page_word(f, page, joined) == 0 || !any_select_456600(f, player) || blocked_43dd70(f) ||
            joined_count_456650(f, page) < 2u)
            continue;
        const auto countdown = page_word(f, page, 0x1c); // whole seconds remain
        set_page_word(f, page, 0x1c, countdown - std::bit_cast<W>(as_signed(countdown) % 60));
        pages.feedback_440880(f, 3);
    }
}
void tick_countdown_456760(FrontendState &f, W page, SourceNavigationPageServices &pages)
{
    const auto before = as_signed(page_word(f, page, 0x1c)) / 60;
    if (joined_count_456650(f, page) < 2u)
    {
        set_page_word(f, page, 0x1c, 0x293);
        return;
    }
    if (page_word(f, page, 0x1c) != 0)
        set_page_word(f, page, 0x1c, page_word(f, page, 0x1c) - 1u);
    if (before != as_signed(page_word(f, page, 0x1c)) / 60)
        pages.feedback_440880(f, 10);
}
bool publish_players_456670(FrontendState &f, W page)
{
    W count = 0;
    for (W player = 1; player < 5u; ++player)
        if (page_word(f, page, 0x4cu + (player - 1u) * 4u) != 0)
        {
            put(f, 0x5e3c0c + count * 4u, player);
            ++count;
        }
    put(f, 0x5e379c, count);
    return count >= 2u;
}
void draw_warning_456220(FrontendState &f, SourceTitlePageServices &draw, SourceMenuPageDrawServices &panels)
{
    const auto descriptor = (blink_43dd60(f) & 0x20u) != 0 ? 0x6fu : 0x70u;
    const SourceMenuRect rect{0x42f00000, 0x439b0000, 0x44020000, 0x43b90000};
    panels.frame_439450(f, 3, descriptor, rect, 0x40);
    panels.fill_439380(f, 6, 2, rect, 0, 0);
    draw.text_438ba0(f, 5, 4, {0x43a00000, 0x43aa0000, 0xce, 0x3fc00000, 0xffffffff, 0x803});
}
void draw_slots_4562b0(FrontendState &f, W page, SourceTitlePageServices &draw, SourceMenuPageDrawServices &panels)
{
    constexpr W slots = 4; // 43D9C0 min(4,4)
    const double centre = double(vehicle_f32(double(slots - 1u) * 0.5));
    W next_label = 0x2d4;
    for (W player = 1; player <= slots; ++player)
    {
        const auto kind = input_kind_437090(f, player);
        (void)input_kind_437090(f, player); // 437050 profile: always 0 after its 437090 call
        const auto x = f32((double(player - 1u) - centre) * 150.0 + 320.0);
        const auto sprite = kind - 1u <= 4u ? 0x171u + (kind - 1u) * 3u : 0u; // 43DCC0, variant 0
        const SourceMenuRect rect{f32(double(as_float(x)) - 64.0), 0x42fc0000, f32(double(as_float(x)) + 64.0),
                                  0x43890000};
        panels.frame_439450(f, 10, 0x6f, rect, 0x40);
        panels.fill_439380(f, 13, 0, rect, 0, 0);
        draw.sprite_438710(f, 12, sprite != 0 ? sprite : 0x170u, {x, 0x43480000, 0x3f4ccccd, 3});
        if (sprite != 0)
            (void)blink_43dd60(f); // 4563B6 discards EAX
        W color = 0xffffffff;
        if (kind != 0)
        {
            const auto joined = 0x4cu + (player - 1u) * 4u;
            W id;
            if (page_word(f, page, joined - 0x14u) == 0)
            {
                color = 0xffc8c8ff;
                id = 0x2d3;
            }
            else if (page_word(f, page, joined) == 0)
            {
                color = (blink_43dd60(f) & 0x20u) != 0 ? 0xffffffffu : 0xffc8c8ffu;
                id = 0x2d2;
            }
            else
                id = next_label++;
            label_438be0(f, 12, 4, x, 0x430c0000, id, 0x3fa00000, color, 3);
        }
        const auto feedback = feedback_kind_437010(f, player);
        if (sprite != 0 && feedback != 0)
            label_438be0(f, 12, 4, x, 0x43820000, feedback + 0x2c7u, 0x3fa00000, color, 3);
    }
}
void draw_countdown_4566b0(FrontendState &f, W page, SourceMenuPageDrawServices &panels)
{
    const auto countdown = as_signed(page_word(f, page, 0x1c));
    format_46280c<1>(f, f.source.source_bytes(0x488768, 3), {std::bit_cast<W>(countdown / 60)}, 0x6250b8, 0x4566db);
    const W color = countdown < 0xf0 ? 0xffff8080u : 0xffffffffu;
    const SourceMenuRect rect{0x43900000, 0x43a00000, 0x43b00000, 0x43b40000};
    panels.frame_439450(f, 10, 0x6f, rect, 0x40);
    panels.fill_439380(f, 13, 2, rect, 0, 0);
    queue_frontend_text_438990(f.source, 12, 0, 0x43a00000, 0x43aa0000, 2, f.source.source_bytes(0x6250b8, 64),
                               0x40000000, color, 3, 0);
}

// ---- Standings33 (4567D0). Object 0x28: +14 choice MenuText, +18 confirmation
// MenuText, +1C arrow phase, +20 confirmation open, +24 tournament complete.
void open_confirmation_456f70(FrontendState &f, W page, SourceMainPageServices &calls)
{
    const auto child = page_word(f, page, 0x18);
    (void)calls.menu_text_event(f, child, 0x13, 0);
    (void)calls.menu_text_event(f, child, 0x1c, 2);
    set_page_word(f, page, 0x20, 1);
}
void close_confirmation_456fa0(FrontendState &f, W page, SourceMainPageServices &calls)
{
    (void)calls.menu_text_event(f, page_word(f, page, 0x18), 0x14, 0);
    set_page_word(f, page, 0x20, 0);
}
void draw_arrow_456bf0(FrontendState &f, W page, SourceTitlePageServices &draw)
{
    if (as_signed(read(f, 0x5e379c)) <= 1)
        return;
    const double phase = double(as_float(page_word(f, page, 0x1c))) * double(as_float(0x40490fdbu));
    const auto x = f32(double(as_float(read(f, 0x4888cc))) - (std::sin(phase) * 20.0 + 110.0));
    const auto y = read(f, 0x4888d0), current = read(f, 0x5e3798);
    draw.sprite_438710(f, 13, current + 0x35u, {x, y, 0x3f800000, 0x203});
    draw.sprite_438710(f, 12, current + 0x31u, {x, y, 0x3f800000, 0x103});
}
void draw_table_456c80(FrontendState &f, W page, SourceMenuPageDrawServices &panels)
{
    const SourceMenuRect rect{0x43200000, 0x42f00000, 0x43f00000, 0x438c0000};
    panels.frame_439450(f, 10, 0x6e, rect, 0x40);
    panels.fill_439380(f, 13, 2, rect, 0, 0);
    const auto mode = read(f, 0x5e3790), races = read(f, 0x5fd040);
    if (mode == 6)
        format_46280c<1>(f, language(f, 0x2a9), {races}, 0x6250f8, 0x456d57);
    else if (mode == 7)
    {
        const auto length = as_signed(read(f, 0x5df648));
        if (length >= 0 && length <= 2)
        {
            const auto limit = read(f, 0x4888ec + W(length) * 4u);
            if (as_signed(races) >= as_signed(limit))
                format_46280c<1>(f, language(f, 0x2af), {races}, 0x6250f8, 0x456d57);
            else
                format_46280c<2>(f, language(f, 0x2a8), {races, limit}, 0x6250f8, 0x456d36);
        }
        else if (length == 3)
            format_46280c<1>(f, language(f, 0x2a9), {races}, 0x6250f8, 0x456d57);
    }
    else
        f.source.source_bytes(0x6250f8, 1)[0] = 0;
    queue_frontend_text_438990(f.source, 12, 0, 0x43a00000, 0x430c0000, 4, f.source.source_bytes(0x6250f8, 64),
                               0x3fa00000, 0xffffffff, 3, 0);
    label_438be0(f, 12, 4, 0x43818000, 0x43200000, 0x2aa, 0x3fa00000, 0xffff8080, 6);
    W points = 0x2ab;
    if (mode == 7)
    {
        const auto scoring = read(f, 0x5df640);
        if (scoring == 1)
            points = 0x2ac;
        else if (scoring == 2)
            points = 0x2ad;
    }
    label_438be0(f, 12, 4, 0x43af0000, 0x43200000, points, 0x3fa00000, 0xffff8080, 6);
    label_438be0(f, 12, 4, 0x43ca8000, 0x43200000, 0xae, 0x3fa00000, 0xffff8080, 3);
    W y = 0x43340000;
    for (W row = 0; as_signed(row) < as_signed(read(f, 0x5e379c)); ++row)
    {
        const auto at = multiplayer_rank_address(row); // NEW (LAN): rows 5 and 6 in the host extension
        format_46280c<1>(f, language(f, 0x1f), {read(f, at) + 1u}, 0x6250f8, 0x456e66);
        // NEW (player names, requested): a player's arcade name replaces "PLAYER N".
        if (const auto player = read(f, at); player < f.source.multiplayer_names.size() &&
                                              f.source.multiplayer_names[player][0] != 0)
        {
            const auto &name = f.source.multiplayer_names[player];
            const auto out = f.source.source_bytes(0x6250f8, 16);
            std::fill(out.begin(), out.end(), std::uint8_t{0});
            for (std::size_t k = 0; k < 15 && name[k] != 0; ++k)
                out[k] = static_cast<std::uint8_t>(name[k]);
        }
        raw_text(f, 0x43730000, y, 0x6250f8, 0xffc8c8ff, 6, 0);
        format_46280c<1>(f, f.source.source_bytes(0x488918, 3), {read(f, at + 4u)}, 0x6250f8, 0x456ea3);
        raw_text(f, 0x43af0000, y, 0x6250f8, 0xffc8c8ff, 6, 0x41600000);
        format_46280c<1>(f, f.source.source_bytes(0x48891c, 3), {read(f, at + 8u)}, 0x6250f8, 0x456ee3);
        raw_text(f, 0x43ca8000, y, 0x6250f8, 0xffc8c8ff, 6, 0x41600000);
        y = f32(double(as_float(y)) + 20.0);
    }
    if (page_word(f, page, 0x24) != 0)
        label_438be0(f, 12, 4, 0x43a00000, y, read(f, 0x5fd010) + 0x2b0u, 0x3fa00000, 0xffffffff, 3);
}

// ---- TournamentSettings20 (455C70). Object 0x30: +14 MenuText, +18..+2C the
// six choices of 5DF634..5DF648 (car choice, track choice, length, scoring,
// opponents, races), each kept in its signed modulo range.
W signed_modulo(W value, std::int32_t range)
{
    return std::bit_cast<W>(as_signed(value) % range);
}
constexpr std::array<std::int32_t, 6> setting_ranges{2, 2, 3, 3, 4, 4};
void label_rows_455f60(FrontendState &f, W page)
{
    constexpr std::array<W, 6> first_text{0x293, 0x295, 0x297, 0x29a, 0x29d, 0x2a1};
    const auto rows = read(f, 0x488740);
    for (W i = 0; i < 6u; ++i)
        put(f, rows + 0x2cu + i * 0x20u, page_word(f, page, 0x18u + i * 4u) + first_text[i]);
}
void store_settings_455fc0(FrontendState &f, W page)
{
    for (W i = 0; i < 6u; ++i)
        put(f, 0x5df634u + i * 4u, page_word(f, page, 0x18u + i * 4u));
}
} // namespace

W create_frontend_tournament_page_43e000(FrontendState &f, W key, SourceNavigationPageServices &pages,
                                         SourceMainPageServices &calls)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), 0x30);
    clear(f, page, 0x30);
    const auto close = read(f, 0x488748), event = read(f, 0x48874c);
    set_page_word(f, page, 8, 0);
    set_page_word(f, page, 12, close);
    set_page_word(f, page, 16, event);
    set_page_word(f, page, 4, 0x12);
    set_page_word(f, page, 0, 0x4797cc);
    // 455C70, which always returns 1.
    set_page_word(f, page, 0x14, menu_child(f, 0x488750, 0x488718, pages));
    const auto child = page_word(f, page, 0x14);
    (void)calls.menu_text_event(f, child, 0x18, 0);
    (void)calls.menu_text_event(f, child, 0x16, 0);
    for (W i = 0; i < 6u; ++i)
        set_page_word(f, page, 0x18u + i * 4u, signed_modulo(read(f, 0x5df634u + i * 4u), setting_ranges[i]));
    put(f, 0x5fd044, 0);
    set_page_word(f, page, 8, key);
    return page;
}
void destroy_frontend_tournament_page_455d70(FrontendState &f, W page)
{
    f.shared_platform()->require_owner_thread();
    close_child(f, page_word(f, page, 0x14));
    set_page_word(f, page, 0x14, 0);
}
W dispatch_frontend_tournament_page_455d90(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                           CampaignScoreMusic &music, SourceMainPageServices &calls,
                                           SourceTitlePageServices &draw)
{
    f.shared_platform()->require_owner_thread();
    const auto child = page_word(f, page, 0x14);
    switch (event)
    {
    case 3: // 455EE5
        label_rows_455f60(f, page);
        calls.background_4392b0(f, 0x292, 0);
        footer_439340(f, 0x2c7, draw);
        (void)calls.menu_text_event(f, child, event, 0);
        break;
    case 2:
    case 11:
    case 12:
    case 20: // 455F02
        (void)calls.menu_text_event(f, child, event, 0);
        break;
    case 16: { // 455DEA
        (void)calls.menu_text_event(f, child, event, 0);
        const auto selected = calls.menu_text_event(f, child, 0x1a, 0);
        if (selected == 0)
        {
            store_settings_455fc0(f, page);
            (void)pop_frontend_page_43eef0(f, pages, music);
        }
        else if (selected <= 6u)
        {
            const auto at = 0x18u + (selected - 1u) * 4u;
            set_page_word(f, page, at, signed_modulo(page_word(f, page, at) + 1u, setting_ranges[selected - 1u]));
        }
        break;
    }
    case 17: // 455EBD
        if (pop_frontend_page_43eef0(f, pages, music) != 0)
            calls.feedback_440890(f, event);
        put(f, 0x5fd044, 1);
        store_settings_455fc0(f, page);
        break;
    case 19: // 455DB1
        appearance(f, 0x63);
        (void)calls.menu_text_event(f, child, event, 0);
        break;
    default:
        break;
    }
    return 0;
}

W create_frontend_join_page_43e000(FrontendState &f, W key)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), 0x5c);
    const auto event = read(f, 0x488764);
    clear(f, page, 0x5c);
    const auto close = read(f, 0x488760);
    set_page_word(f, page, 4, 0x1c);
    set_page_word(f, page, 12, close);
    set_page_word(f, page, 16, event);
    set_page_word(f, page, 0, 0x479870);
    set_page_word(f, page, 8, 0);
    // 456010, which always returns 1.
    set_page_word(f, page, 0x1c, 0x293);
    set_page_word(f, page, 0x14, 0xf);
    set_page_word(f, page, 0x18, 0);
    for (W i = 0; i < 5u; ++i)
    {
        set_page_word(f, page, 0x34u + i * 4u, 0);
        set_page_word(f, page, 0x48u + i * 4u, 0);
    }
    put(f, 0x5e379c, 0);
    put(f, 0x5e3c0c, 0);
    put(f, 0x5e3c08, 0);
    put(f, 0x5e3c10, 0);
    put(f, 0x5e3c14, 0);
    put(f, 0x5e3c18, 0);
    refresh_inputs_456070(f, page);
    set_page_word(f, page, 8, key);
    return page;
}
void destroy_frontend_join_page_4560b0(FrontendState &, W) {} // complete source RET
W dispatch_frontend_join_page_4560c0(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                     CampaignScoreMusic &music, SourceMainPageServices &calls,
                                     SourceTitlePageServices &draw, SourceMenuPageDrawServices &panels)
{
    f.shared_platform()->require_owner_thread();
    switch (event)
    {
    case 1: // 45610C
        if (page_word(f, page, 0x14) != 0)
        {
            set_page_word(f, page, 0x14, page_word(f, page, 0x14) - 1u);
            break;
        }
        update_joins_4564b0(f, page, pages);
        tick_countdown_456760(f, page, pages);
        if (page_word(f, page, 0x1c) == 0 && publish_players_456670(f, page))
        {
            pages.feedback_440880(f, 3);
            (void)pop_frontend_page_43eef0(f, pages, music);
        }
        break;
    case 3: // 456179
        calls.background_4392b0(f, 0xc1, 0);
        footer_439340(f, 0xd0, draw);
        if (count_frontend_players_437100(f) < 2u)
        {
            if (page_word(f, page, 0x18) == 0)
            {
                pages.feedback_440880(f, 7);
                set_page_word(f, page, 0x18, 1);
            }
            draw_warning_456220(f, draw, panels);
        }
        else if (page_word(f, page, 0x18) != 0)
        {
            pages.feedback_440880(f, 8);
            set_page_word(f, page, 0x18, 0);
        }
        draw_slots_4562b0(f, page, draw, panels);
        if (page_word(f, page, 0x18) == 0)
            draw_countdown_4566b0(f, page, panels);
        break;
    case 17: // 45615A
        pages.feedback_440880(f, 2);
        put(f, 0x5e3c08, 1);
        (void)pop_frontend_page_43eef0(f, pages, music);
        break;
    case 19: // 4560DE
        appearance(f, 0x63);
        break;
    default:
        break;
    }
    return 0;
}

W create_frontend_standings_page_43e000(FrontendState &f, W key, SourceNavigationPageServices &pages,
                                        SourceMainPageServices &calls)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), 0x28);
    clear(f, page, 0x28);
    set_page_word(f, page, 8, 0);
    set_page_word(f, page, 12, read(f, 0x4888f8));
    set_page_word(f, page, 16, read(f, 0x4888fc));
    set_page_word(f, page, 4, 0x26);
    set_page_word(f, page, 0, 0x4798ac);
    // 4567D0, which always returns 1.
    set_page_word(f, page, 0x24, 0);
    put(f, 0x4888e8, 0x488820);
    if (read(f, 0x5e3790) == 7)
    {
        const auto length = as_signed(read(f, 0x5df648));
        if (length >= 0 && length <= 2 &&
            as_signed(read(f, 0x5fd040)) >= as_signed(read(f, 0x4888ec + W(length) * 4u)))
        {
            put(f, 0x4888e8, 0x488880); // the only row is "finish"
            set_page_word(f, page, 0x24, 1);
        }
    }
    set_page_word(f, page, 0x14, menu_child(f, 0x488900, 0x4888c0, pages));
    const auto choice = page_word(f, page, 0x14);
    (void)calls.menu_text_event(f, choice, 0x18, 0);
    (void)calls.menu_text_event(f, choice, 0x16, 0);
    set_page_word(f, page, 0x1c, 0);
    set_page_word(f, page, 0x20, 0);
    set_page_word(f, page, 0x18, menu_child(f, 0x48890c, 0x4887f0, pages));
    (void)calls.menu_text_event(f, page_word(f, page, 0x18), 0x18, 0);
    put(f, 0x5fcfec, 0);
    set_page_word(f, page, 8, key);
    return page;
}
void destroy_frontend_standings_page_456910(FrontendState &f, W page)
{
    f.shared_platform()->require_owner_thread();
    close_child(f, page_word(f, page, 0x14));
    const auto confirmation = page_word(f, page, 0x18);
    set_page_word(f, page, 0x14, 0);
    close_child(f, confirmation);
    set_page_word(f, page, 0x18, 0);
}
W dispatch_frontend_standings_page_456950(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                          CampaignScoreMusic &music, SourceMainPageServices &calls,
                                          SourceTitlePageServices &draw, SourceMenuPageDrawServices &panels)
{
    f.shared_platform()->require_owner_thread();
    const auto active = [&] { return page_word(f, page, page_word(f, page, 0x20) != 0 ? 0x18u : 0x14u); };
    switch (event)
    {
    case 2: { // 456ACF
        (void)calls.menu_text_event(f, page_word(f, page, 0x14), event, 0);
        (void)calls.menu_text_event(f, page_word(f, page, 0x18), event, 0);
        const double phase = double(as_float(page_word(f, page, 0x1c))) + double(as_float(0x3cf5c28fu));
        set_page_word(f, page, 0x1c, f32(phase - std::trunc(phase))); // 462860 FTOL then FSUBR
        break;
    }
    case 3: { // 456B0B
        draw_table_456c80(f, page, panels);
        draw_arrow_456bf0(f, page, draw);
        set_frontend_clip_438190(f.source, {0, 0, 0x44200000, 0x43f00000});
        (void)calls.menu_text_event(f, page_word(f, page, 0x14), event, 0);
        (void)calls.menu_text_event(f, page_word(f, page, 0x18), event, 0);
        const auto mode = read(f, 0x5e3790);
        if (mode == 6)
            calls.background_4392b0(f, 0x28c, 0);
        else if (mode == 7)
        {
            const auto scoring = read(f, 0x5df640);
            if (scoring <= 2u)
                calls.background_4392b0(f, 0x2a5u + scoring, 0);
        }
        break;
    }
    case 11:
    case 12: // 456A5A
        (void)calls.menu_text_event(f, active(), event, 0);
        break;
    case 16: // 4569B3
        if (page_word(f, page, 0x20) != 0)
        {
            const auto child = page_word(f, page, 0x18);
            (void)calls.menu_text_event(f, child, event, 0);
            if (calls.menu_text_event(f, child, 0x1a, 0) == 1)
            {
                close_confirmation_456fa0(f, page, calls);
                break;
            }
            put(f, 0x5fcfec, 2);
            (void)pop_frontend_page_43eef0(f, pages, music);
            break;
        }
        else
        {
            const auto child = page_word(f, page, 0x14);
            (void)calls.menu_text_event(f, child, event, 0);
            const auto selected = calls.menu_text_event(f, child, 0x1a, 0);
            if (selected == 0)
            {
                put(f, 0x5fcfec, page_word(f, page, 0x24) != 0 ? 2u : 1u);
                (void)pop_frontend_page_43eef0(f, pages, music);
            }
            else if (selected == 1)
                open_confirmation_456f70(f, page, calls);
        }
        break;
    case 17: // 456A8F
        if (page_word(f, page, 0x24) != 0)
        {
            pages.feedback_440880(f, 9);
            break;
        }
        calls.feedback_440890(f, event);
        if (page_word(f, page, 0x20) != 0)
            close_confirmation_456fa0(f, page, calls);
        else
            open_confirmation_456f70(f, page, calls);
        break;
    case 19: // 456976
        appearance(f, 0x5f);
        [[fallthrough]];
    case 20: // 45699E
        (void)calls.menu_text_event(f, page_word(f, page, 0x14), event, 0);
        break;
    default:
        break;
    }
    return 0;
}
} // namespace sgn::retail
