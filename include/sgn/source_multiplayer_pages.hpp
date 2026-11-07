#pragma once
#include "sgn/source_main_page_navigation.hpp"
#include "sgn/source_menu_page_draw.hpp"
#include "sgn/source_title_page.hpp"

namespace sgn::retail
{
// Factory selector 20 (43E830) stores source page type 18: the tournament
// settings 455C70 with one MenuText child over the 5DF634..5DF648 choices.
std::uint32_t create_frontend_tournament_page_43e000(FrontendState &, std::uint32_t music_key,
                                                     SourceNavigationPageServices &, SourceMainPageServices &);
void destroy_frontend_tournament_page_455d70(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_frontend_tournament_page_455d90(FrontendState &, std::uint32_t page, std::uint32_t event,
                                                       SourceNavigationPageServices &, CampaignScoreMusic &,
                                                       SourceMainPageServices &, SourceTitlePageServices &);
// Factory selector 24 (43EBE5) stores source page type 28: the multiplayer join
// lobby 456010. Players press button 5/6 to join; the 0x293 countdown publishes
// the joined physical inputs to 5E3C0C and their count to 5E379C. Close 4560B0 is RET.
std::uint32_t create_frontend_join_page_43e000(FrontendState &, std::uint32_t music_key);
void destroy_frontend_join_page_4560b0(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_frontend_join_page_4560c0(FrontendState &, std::uint32_t page, std::uint32_t event,
                                                 SourceNavigationPageServices &, CampaignScoreMusic &,
                                                 SourceMainPageServices &, SourceTitlePageServices &,
                                                 SourceMenuPageDrawServices &);
// Factory selector 33 (43ED3B) stores source page type 38: the multiplayer
// standings 4567D0 with its two MenuText children; result word 5FCFEC.
std::uint32_t create_frontend_standings_page_43e000(FrontendState &, std::uint32_t music_key,
                                                    SourceNavigationPageServices &, SourceMainPageServices &);
void destroy_frontend_standings_page_456910(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_frontend_standings_page_456950(FrontendState &, std::uint32_t page, std::uint32_t event,
                                                      SourceNavigationPageServices &, CampaignScoreMusic &,
                                                      SourceMainPageServices &, SourceTitlePageServices &,
                                                      SourceMenuPageDrawServices &);
} // namespace sgn::retail
