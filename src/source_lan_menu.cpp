// NEW (not in the 2001 game): see include/sgn/source_lan_menu.hpp.
#include "sgn/source_lan_menu.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/lan_session.hpp"
#include "sgn/race_session.hpp"
#include "sgn/frontend_page_words.hpp"
#include <bit>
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
void line(FrontendState &f, W y, std::span<const std::uint8_t> text, W color, float scale = 1.25f)
{
    queue_frontend_text_438990(f.source, 12, 0, 0x43a00000, y, 4, text, std::bit_cast<W>(scale), color, 3, 0);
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
constexpr W white = 0xffffffff, soft = 0xffc8c8ff, grey = 0xff9090a0, red = 0xffff8080;
constexpr unsigned visible_hosts = 6;
// The joining PC's list: one row per host that answered, the chosen one marked.
void draw_host_list(FrontendState &f, W page, std::array<std::uint8_t, 96> &buffer)
{
    auto &lan = lan::session();
    const auto &hosts = lan.hosts();
    if (lan.joining())
    {
        line(f, at(200), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 10)).finish(), white);
        line(f, at(240), host_graphics_menu::Latin1Text(buffer).append(upper(lan.peer_name())).finish(), soft);
        return;
    }
    line(f, at(120), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 5)).finish(), white);
    if (hosts.empty())
    {
        line(f, at(200), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 8)).finish(), grey, 1.0f);
        return;
    }
    const auto selected = std::min<W>(page_word(f, page, 0x14), W(hosts.size() - 1u));
    const auto first = selected >= visible_hosts ? selected - visible_hosts + 1u : 0u;
    for (W i = first; i < hosts.size() && i < first + visible_hosts; ++i)
    {
        const auto &h = hosts[i];
        const auto row = upper(h.name) + u8"   " + std::u8string(h.address.begin(), h.address.end());
        const auto text = (i == selected ? u8"> " + row + u8" <" : row);
        line(f, at(170.0f + 28.0f * float(i - first)), host_graphics_menu::Latin1Text(buffer).append(text).finish(),
             i == selected ? white : grey, 1.0f);
    }
    line(f, at(350), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 9)).finish(), soft, 1.0f);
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
        if (lan.role() == lan::Role::host)
        {
            line(f, at(200), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 4)).finish(), white);
            const auto name = upper(lan::Session::machine_name()) + u8"   " +
                              std::u8string(lan.local_address().begin(), lan.local_address().end());
            line(f, at(240), host_graphics_menu::Latin1Text(buffer).append(name).finish(), soft);
        }
        else if (lan.connected())
        {
            line(f, at(200), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 6)).finish(), white);
            line(f, at(240), host_graphics_menu::Latin1Text(buffer).append(upper(lan.peer_name())).finish(), soft);
        }
        else
            draw_host_list(f, page, buffer);
        line(f, at(380), host_graphics_menu::Latin1Text(buffer).append(lan_string(f, 7)).finish(), red, 1.0f);
        break;
    }
    case 11:
    case 12: {
        // NEW (LAN): choose a host in the list.
        const auto count = W(lan.hosts().size());
        if (lan.role() != lan::Role::client || lan.connected() || lan.joining() || count == 0)
            break;
        auto selected = std::min(page_word(f, page, 0x14), count - 1u);
        if (event == 11 && selected > 0)
            --selected;
        else if (event == 12 && selected + 1u < count)
            ++selected;
        else
            break;
        set_page_word(f, page, 0x14, selected);
        calls.feedback_440890(f, event);
        break;
    }
    case 16:
        if (lan.role() == lan::Role::client && !lan.connected() && !lan.joining() && !lan.hosts().empty())
        {
            lan.join(std::min<W>(page_word(f, page, 0x14), W(lan.hosts().size() - 1u)));
            calls.feedback_440890(f, event);
        }
        break;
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
