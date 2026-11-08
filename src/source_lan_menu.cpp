// NEW (not in the 2001 game): see include/sgn/source_lan_menu.hpp.
#include "sgn/source_lan_menu.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/lan_session.hpp"
#include "sgn/race_session.hpp"
#include "sgn/frontend_page_words.hpp"
#include <string>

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
void line(FrontendState &f, W y, std::span<const std::uint8_t> text, W color)
{
    queue_frontend_text_438990(f.source, 12, 0, 0x43a00000, y, 4, text, 0x3fa00000, color, 3, 0);
}
} // namespace
void refresh_lan_texts(FrontendState &f)
{
    for (unsigned i = 0; i < 8; ++i)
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
std::uint32_t lan_remote_slot(std::uint32_t local_slot) noexcept
{
    return local_slot == 4u ? 3u : 4u;
}
std::uint32_t create_frontend_lan_wait_page(FrontendState &f, W key)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), 0x18);
    for (W offset = 0; offset < 0x18u; offset += 4u)
        set_page_word(f, page, offset, 0);
    set_page_word(f, page, 4, 4);
    set_page_word(f, page, 12, lan_wait_page_close);
    set_page_word(f, page, 16, lan_wait_page_event);
    set_page_word(f, page, 8, key);
    refresh_lan_texts(f);
    return page;
}
std::uint32_t dispatch_frontend_lan_wait_page(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                              CampaignScoreMusic &music, SourceMainPageServices &calls)
{
    f.shared_platform()->require_owner_thread();
    auto &lan = lan::session();
    switch (event)
    {
    case 1:
        lan.poll();
        if (lan.role() == lan::Role::host ? lan.connected() : lan.race_pending())
        {
            pages.feedback_440880(f, 3);
            (void)pop_frontend_page_43eef0(f, pages, music);
        }
        break;
    case 3: {
        calls.background_4392b0(f, 188, 0);
        std::array<std::uint8_t, 96> buffer;
        const auto status = lan.role() == lan::Role::host ? 4u : lan.connected() ? 6u : 5u;
        line(f, 0x43480000, host_graphics_menu::Latin1Text(buffer).append(lan_string(f, status)).finish(), 0xffffffff);
        if (lan.role() == lan::Role::host && !lan.local_address().empty())
        {
            const auto address = u8"IP: " + std::u8string(lan.local_address().begin(), lan.local_address().end());
            line(f, 0x43700000, host_graphics_menu::Latin1Text(buffer).append(address).finish(), 0xffc8c8ff);
        }
        line(f, 0x439b0000, host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 7)).finish(), 0xffff8080);
        (void)page;
        break;
    }
    case 17:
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
        break;
    default:
        break;
    }
    return 0;
}
} // namespace sgn::retail
