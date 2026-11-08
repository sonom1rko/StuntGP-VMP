// NEW (not in the 2001 game): see include/sgn/host_controls_page.hpp.
#include "sgn/host_controls_page.hpp"
#include "sgn/host_controls.hpp"
#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/race_session.hpp"
#include "sgn/retail_frontend_font_metrics.hpp"
#include "sgn/frontend_page_words.hpp"
#include "sgn/menu_keyboard_acquisition.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using host_graphics_menu::Latin1Text;
namespace controls = sgn::host_controls;
using controls::action_count;

// ---- Texts: English, Nederlands, Deutsch, Svenska, Italiano, Espanol, Francais ----
enum class Text : unsigned
{
    options_label,
    options_help,
    keyboard_label,
    keyboard_help,
    controller_label,
    controller_help,
    reset_label,
    reset_help,
    keyboard_action_help,
    controller_action_help,
    press_key,
    press_button,
    cancel_help,
    stick,
    stick_help,
    none,
    no_controller,
    button,
    reset_question,
    reset_confirm,
    reset_confirm_help,
    reset_cancel,
    reset_cancel_help,
    count
};
// ---- Texts: English, Nederlands, Deutsch, Svenska, Italiano, Espanol, Francais ----
using Strings = std::array<std::u8string_view, static_cast<unsigned>(Text::count)>;
constexpr std::array<Strings, 7> texts{{
    {u8"CONTROLS", u8"Assign keys, mouse buttons and controller buttons.", u8"KEYBOARD & MOUSE",
     u8"Choose the keys and mouse buttons for driving.", u8"CONTROLLER", u8"Choose the controller buttons for driving.",
     u8"DEFAULTS", u8"Restore the original keys and buttons.", u8"Press ENTER, then the new key or mouse button.",
     u8"Press ENTER, then the new controller button.", u8"PRESS A KEY", u8"PRESS A BUTTON", u8"ESC to cancel.",
     u8"STICK", u8"Uses the stick in this controller mode.", u8"NONE", u8"NO CONTROLLER CONNECTED", u8"BUTTON", u8"RESET CONTROLS?", u8"RESET",
     u8"Every key and button goes back to the original.", u8"CANCEL", u8"Keep the current controls."},
    {u8"BESTURING", u8"Wijs toetsen, muisknoppen en controllerknoppen toe.", u8"TOETSENBORD & MUIS",
     u8"Kies de toetsen en muisknoppen om te rijden.", u8"CONTROLLER", u8"Kies de controllerknoppen om te rijden.",
     u8"STANDAARD", u8"Herstel de oorspronkelijke toetsen en knoppen.",
     u8"Druk op ENTER en dan op de nieuwe toets of muisknop.", u8"Druk op ENTER en dan op de nieuwe controllerknop.",
     u8"DRUK OP EEN TOETS", u8"DRUK OP EEN KNOP", u8"ESC om te annuleren.", u8"STICK",
     u8"Gebruikt de stick in deze controllermodus.", u8"GEEN", u8"GEEN CONTROLLER VERBONDEN", u8"KNOP", u8"BESTURING HERSTELLEN?", u8"HERSTELLEN",
     u8"Alle toetsen en knoppen worden weer zoals origineel.", u8"ANNULEREN", u8"Huidige besturing behouden."},
    {u8"STEUERUNG", u8"Tasten, Maustasten und Controllertasten belegen.", u8"TASTATUR & MAUS",
     u8"Tasten und Maustasten zum Fahren wählen.", u8"CONTROLLER", u8"Controllertasten zum Fahren wählen.",
     u8"STANDARD", u8"Ursprüngliche Tasten wiederherstellen.", u8"ENTER drücken, dann die neue Taste oder Maustaste.",
     u8"ENTER drücken, dann die neue Controllertaste.", u8"TASTE DRÜCKEN", u8"KNOPF DRÜCKEN", u8"ESC zum Abbrechen.",
     u8"STICK", u8"Nutzt in diesem Modus den Stick.", u8"KEINE", u8"KEIN CONTROLLER VERBUNDEN", u8"TASTE", u8"STEUERUNG ZURÜCKSETZEN?", u8"ZURÜCKSETZEN",
     u8"Alle Tasten werden wieder wie im Original belegt.", u8"ABBRECHEN", u8"Aktuelle Belegung behalten."},
    {u8"KONTROLLER", u8"Tilldela tangenter, musknappar och handkontrollsknappar.", u8"TANGENTBORD & MUS",
     u8"Välj tangenter och musknappar för att köra.", u8"HANDKONTROLL", u8"Välj handkontrollens knappar för att köra.",
     u8"STANDARD", u8"Återställ de ursprungliga tangenterna och knapparna.",
     u8"Tryck ENTER och sedan den nya tangenten eller musknappen.",
     u8"Tryck ENTER och sedan den nya knappen på handkontrollen.", u8"TRYCK PÅ EN TANGENT", u8"TRYCK PÅ EN KNAPP",
     u8"ESC för att avbryta.", u8"SPAK", u8"Använder spaken i detta läge.", u8"INGEN", u8"INGEN HANDKONTROLL ANSLUTEN",
     u8"KNAPP", u8"ÅTERSTÄLLA KONTROLLER?", u8"ÅTERSTÄLL",
     u8"Alla tangenter och knappar blir som i originalet.", u8"AVBRYT", u8"Behåll de nuvarande kontrollerna."},
    {u8"COMANDI", u8"Assegna tasti, pulsanti del mouse e del controller.", u8"TASTIERA E MOUSE",
     u8"Scegli i tasti e i pulsanti del mouse per guidare.", u8"CONTROLLER",
     u8"Scegli i pulsanti del controller per guidare.", u8"PREDEFINITI", u8"Ripristina i tasti e i pulsanti originali.",
     u8"Premi INVIO, poi il nuovo tasto o pulsante del mouse.", u8"Premi INVIO, poi il nuovo pulsante del controller.",
     u8"PREMI UN TASTO", u8"PREMI UN PULSANTE", u8"ESC per annullare.", u8"LEVETTA", u8"In questa modalità usa la levetta.",
     u8"NESSUNO", u8"NESSUN CONTROLLER COLLEGATO", u8"PULSANTE", u8"RIPRISTINARE I COMANDI?", u8"RIPRISTINA",
     u8"Tutti i tasti e i pulsanti tornano quelli originali.", u8"ANNULLA", u8"Mantieni i comandi attuali."},
    {u8"CONTROLES", u8"Asigna teclas, botones del ratón y del mando.", u8"TECLADO Y RATÓN",
     u8"Elige las teclas y los botones del ratón para conducir.", u8"MANDO", u8"Elige los botones del mando para conducir.",
     u8"PREDETERMINADOS", u8"Restaura las teclas y botones originales.",
     u8"Pulsa ENTER y luego la nueva tecla o botón del ratón.", u8"Pulsa ENTER y luego el nuevo botón del mando.",
     u8"PULSA UNA TECLA", u8"PULSA UN BOTÓN", u8"ESC para cancelar.", u8"PALANCA", u8"En este modo usa la palanca.",
     u8"NINGUNO", u8"NINGÚN MANDO CONECTADO", u8"BOTÓN", u8"RESTAURAR CONTROLES?", u8"RESTAURAR",
     u8"Todas las teclas y botones vuelven a los originales.", u8"CANCELAR", u8"Mantener los controles actuales."},
    {u8"COMMANDES", u8"Attribuez touches, boutons de souris et de manette.", u8"CLAVIER ET SOURIS",
     u8"Choisissez les touches et boutons de souris pour piloter.", u8"MANETTE",
     u8"Choisissez les boutons de la manette pour piloter.", u8"PAR DÉFAUT", u8"Rétablit les touches et boutons d'origine.",
     u8"Appuyez sur ENTRÉE, puis sur la nouvelle touche ou le bouton de souris.",
     u8"Appuyez sur ENTRÉE, puis sur le nouveau bouton de la manette.", u8"APPUYEZ SUR UNE TOUCHE",
     u8"APPUYEZ SUR UN BOUTON", u8"ÉCHAP pour annuler.", u8"STICK", u8"Utilise le stick dans ce mode.", u8"AUCUNE",
     u8"AUCUNE MANETTE CONNECTÉE", u8"BOUTON", u8"RÉTABLIR LES COMMANDES ?", u8"RÉTABLIR",
     u8"Toutes les touches et boutons reviennent à l'origine.", u8"ANNULER", u8"Garder les commandes actuelles."},
}};
constexpr std::array<std::array<std::u8string_view, action_count>, 7> action_labels{{
    {u8"ACCELERATE", u8"BRAKE", u8"STEER LEFT", u8"STEER RIGHT", u8"GEAR SHIFT", u8"STUNTS", u8"TURBO", u8"HORN",
     u8"CONFIRM", u8"PAUSE"},
    {u8"GAS", u8"REMMEN", u8"LINKS", u8"RECHTS", u8"SCHAKELEN", u8"STUNTS", u8"TURBO", u8"CLAXON", u8"BEVESTIGEN",
     u8"PAUZE"},
    {u8"GAS", u8"BREMSE", u8"LINKS", u8"RECHTS", u8"SCHALTEN", u8"STUNTS", u8"TURBO", u8"HUPE", u8"BESTÄTIGEN",
     u8"PAUSE"},
    {u8"GAS", u8"BROMS", u8"VÄNSTER", u8"HÖGER", u8"VÄXLA", u8"STUNTS", u8"TURBO", u8"TUTA", u8"BEKRÄFTA", u8"PAUS"},
    {u8"ACCELERATORE", u8"FRENO", u8"SINISTRA", u8"DESTRA", u8"CAMBIO MARCIA", u8"ACROBAZIE", u8"TURBO", u8"CLACSON",
     u8"CONFERMA", u8"PAUSA"},
    {u8"ACELERAR", u8"FRENAR", u8"IZQUIERDA", u8"DERECHA", u8"CAMBIAR MARCHA", u8"ACROBACIAS", u8"TURBO", u8"CLAXON",
     u8"CONFIRMAR", u8"PAUSA"},
    {u8"ACCÉLÉRER", u8"FREINER", u8"GAUCHE", u8"DROITE", u8"CHANGER VITESSE", u8"CASCADES", u8"TURBO", u8"KLAXON",
     u8"CONFIRMER", u8"PAUSE"},
}};
// Named keys: arrows, space, return, escape, shift, ctrl, alt, mouse left/right/middle, tab, backspace.
constexpr std::array<std::uint8_t, 15> special_keys{0x26, 0x28, 0x25, 0x27, 0x20, 0x0d, 0x1b, 0x10,
                                                    0x11, 0x12, 0x01, 0x02, 0x04, 0x09, 0x08};
constexpr std::array<std::array<std::u8string_view, 15>, 7> special_names{{
    {u8"UP", u8"DOWN", u8"LEFT", u8"RIGHT", u8"SPACE", u8"ENTER", u8"ESC", u8"SHIFT", u8"CTRL", u8"ALT", u8"LEFT MOUSE",
     u8"RIGHT MOUSE", u8"MIDDLE MOUSE", u8"TAB", u8"BACKSPACE"},
    {u8"OMHOOG", u8"OMLAAG", u8"LINKS", u8"RECHTS", u8"SPATIE", u8"ENTER", u8"ESC", u8"SHIFT", u8"CTRL", u8"ALT",
     u8"LINKER MUISKNOP", u8"RECHTER MUISKNOP", u8"MIDDELSTE MUISKNOP", u8"TAB", u8"BACKSPACE"},
    {u8"HOCH", u8"RUNTER", u8"LINKS", u8"RECHTS", u8"LEERTASTE", u8"ENTER", u8"ESC", u8"UMSCHALT", u8"STRG", u8"ALT",
     u8"LINKE MAUSTASTE", u8"RECHTE MAUSTASTE", u8"MITTLERE MAUSTASTE", u8"TAB", u8"RÜCKTASTE"},
    {u8"UPP", u8"NER", u8"VÄNSTER", u8"HÖGER", u8"MELLANSLAG", u8"ENTER", u8"ESC", u8"SKIFT", u8"CTRL", u8"ALT",
     u8"VÄNSTER MUSKNAPP", u8"HÖGER MUSKNAPP", u8"MITTENKNAPP", u8"TAB", u8"BACKSTEG"},
    {u8"SU", u8"GIÙ", u8"SINISTRA", u8"DESTRA", u8"SPAZIO", u8"INVIO", u8"ESC", u8"MAIUSC", u8"CTRL", u8"ALT",
     u8"MOUSE SINISTRO", u8"MOUSE DESTRO", u8"MOUSE CENTRALE", u8"TAB", u8"BACKSPACE"},
    {u8"ARRIBA", u8"ABAJO", u8"IZQUIERDA", u8"DERECHA", u8"ESPACIO", u8"ENTER", u8"ESC", u8"MAYÚS", u8"CTRL", u8"ALT",
     u8"RATÓN IZQ.", u8"RATÓN DER.", u8"RATÓN CENTRAL", u8"TAB", u8"RETROCESO"},
    {u8"HAUT", u8"BAS", u8"GAUCHE", u8"DROITE", u8"ESPACE", u8"ENTRÉE", u8"ÉCHAP", u8"MAJ", u8"CTRL", u8"ALT",
     u8"CLIC GAUCHE", u8"CLIC DROIT", u8"CLIC MILIEU", u8"TAB", u8"RETOUR"},
}};
// The other keys a row can show (letters, digits, function and keypad keys, punctuation).
std::string plain_key_name(std::uint8_t key)
{
    if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
        return std::string(1, char(key));
    if (key >= 0x60 && key <= 0x69)
        return "NUM " + std::to_string(key - 0x60);
    if (key >= 0x70 && key <= 0x87)
        return "F" + std::to_string(key - 0x6f);
    switch (key)
    {
    case 0x13: return "PAUSE";
    case 0x14: return "CAPS LOCK";
    case 0x21: return "PAGE UP";
    case 0x22: return "PAGE DOWN";
    case 0x23: return "END";
    case 0x24: return "HOME";
    case 0x2d: return "INS";
    case 0x2e: return "DEL";
    case 0x6a: return "NUM *";
    case 0x6b: return "NUM +";
    case 0x6d: return "NUM -";
    case 0x6e: return "NUM .";
    case 0x6f: return "NUM /";
    case 0xa0: return "LEFT SHIFT";
    case 0xa1: return "RIGHT SHIFT";
    case 0xa2: return "LEFT CTRL";
    case 0xa3: return "RIGHT CTRL";
    case 0xa4: return "LEFT ALT";
    case 0xa5: return "RIGHT ALT";
    case 0x05: return "MOUSE 4";
    case 0x06: return "MOUSE 5";
    case 0xba: return ";";
    case 0xbb: return "=";
    case 0xbc: return ",";
    case 0xbd: return "-";
    case 0xbe: return ".";
    case 0xbf: return "/";
    case 0xc0: return "`";
    case 0xdb: return "[";
    case 0xdc: return "\\";
    case 0xdd: return "]";
    case 0xde: return "'";
    default: break;
    }
    static constexpr char hex[] = "0123456789ABCDEF";
    return std::string("KEY ") + hex[key >> 4] + hex[key & 15];
}


unsigned language_index(std::uint32_t frontend_flag)
{
    return host_graphics_menu::language_position(host_graphics_menu::language_for_flag(frontend_flag));
}
std::u8string_view text(unsigned language, Text id)
{
    return texts.at(language).at(static_cast<unsigned>(id));
}
std::u8string_view action_label(unsigned language, unsigned action)
{
    return action_labels.at(language).at(action);
}
std::u8string_view separator(unsigned language)
{
    return language == 6 ? u8" : " : u8": ";
}
void append_key_name(Latin1Text &out, unsigned language, std::uint8_t key)
{
    if (key == 0)
    {
        out.append(text(language, Text::none));
        return;
    }
    const auto named = std::find(special_keys.begin(), special_keys.end(), key);
    if (named != special_keys.end())
    {
        out.append(special_names.at(language)[std::size_t(named - special_keys.begin())]);
        return;
    }
    const auto name = plain_key_name(key);
    out.append(std::u8string_view(reinterpret_cast<const char8_t *>(name.data()), name.size()));
}
void append_button_name(Latin1Text &out, unsigned language, std::uint8_t button)
{
    out.append(text(language, Text::button)).append(u8" ");
    const auto number = std::to_string(unsigned(button) + 1u);
    out.append(std::u8string_view(reinterpret_cast<const char8_t *>(number.data()), number.size()));
}
std::span<const std::uint8_t> named_keys()
{
    return special_keys;
}

// ---- Host words (FrontendSourceStorage::host_controls_menu) ----
constexpr W host_base = FrontendSourceStorage::host_controls_base;
constexpr W name_words = 0;
constexpr W main_descriptor_words = 4, main_row_words = 16, main_row_capacity = 5;
constexpr W list_descriptor_words = 56, list_row_words = 68, list_row_capacity = action_count + 1;
constexpr W confirm_descriptor_words = 156, confirm_row_words = 168, confirm_row_capacity = 3;
static_assert(list_row_words + list_row_capacity * 8 <= confirm_descriptor_words);
static_assert(main_row_words + main_row_capacity * 8 <= list_descriptor_words);
static_assert(confirm_row_words + confirm_row_capacity * 8 <=
              std::tuple_size_v<decltype(FrontendSourceStorage::host_controls_menu)>);
constexpr W host_address(W words)
{
    return host_base + words * 4u;
}
// Page object: the 24 bytes of 43E000's pages, then the mode.
constexpr W mode_offset = 24, page_bytes = 28;
enum Mode : W
{
    main_mode,
    keyboard_mode,
    controller_mode,
    confirm_mode // DEFAULTS asks first
};
bool binding_mode(W mode)
{
    return mode == keyboard_mode || mode == controller_mode;
}
// Main rows (their IDs) and text identities.
enum MainRow : W
{
    keyboard_row = 1,
    controller_row,
    original_row,
    reset_row
};
enum ConfirmRow : W
{
    confirm_reset_row = 1,
    confirm_cancel_row
};
constexpr W text_family = 0x7e251000u;
constexpr W main_text = 0x7e251000u;  // + Text (options label/help, keyboard, controller, reset)
constexpr W list_label = 0x7e251100u; // + mode * 0x20 + action
constexpr W list_help = 0x7e251200u;
bool host_text(W id)
{
    return (id & 0xfffff000u) == text_family;
}

using sgn::retail::frontend_page_words::page_object_bytes;
using sgn::retail::frontend_page_words::page_pool;
using sgn::retail::frontend_page_words::page_word;
using sgn::retail::frontend_page_words::set_page_word;
using sgn::retail::frontend_page_words::source_word;
void write_row(FrontendState &f, W row, W id, W text, W help)
{
    const std::array<W, 8> words{id, 0xffc8c8ffu, 0xffffffffu, text, help, 1u, 0u, 0u}; // as every Options row
    for (W i = 0; i < 8; ++i)
        source_word(f, row + i * 4u) = words[i];
}
void clear_row(FrontendState &f, W row)
{
    for (W i = 0; i < 8; ++i)
        source_word(f, row + i * 4u) = 0;
}
unsigned language(FrontendState &f)
{
    return language_index(f.source.source_word(0x5e37b8));
}

// ---- The device a binding page edits ----
struct Target
{
    unsigned bank{}, profile{};
    int slot{-1}; // the physical input slot, -1: no such device connected
};
std::uint32_t slot_kind(RaceSessionState &w, unsigned slot)
{
    return w.menu_input.raw_words[slot].word_0 != 0 ? w.source_input.acquisition.physical[slot].word_0c : 0u;
}
Target target(RaceSessionState &w, W mode)
{
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        const auto kind = slot_kind(w, slot);
        const bool keyboard = kind == 1;
        if (kind >= 1 && kind <= 6 && keyboard == (mode == keyboard_mode))
            return {controls::profile_banks[kind - 1], std::min(w.source_input.physical[slot].profile_index, 3u),
                    int(slot)};
    }
    // Not connected: the keyboard's first profile, or the bank of a controller connected later (kind 5).
    return {mode == keyboard_mode ? 0u : 2u, 0u, -1};
}
std::uint8_t &profile_byte(RaceSessionState &w, const Target &t, unsigned index)
{
    return reinterpret_cast<std::uint8_t *>(w.source_input.profiles[t.bank].data())[t.profile * 13u + index];
}
bool controller_button(RaceSessionState &w, int slot, unsigned button)
{
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(w.source_input.acquisition.physical[slot].words_from_2c.data());
    return bytes[0x68u - 0x2cu + button] != 0; // the 32 DirectInput button bytes at +68
}
void save(RaceSessionState &w)
{
    std::error_code error;
    const auto root = std::filesystem::current_path(error); // the game folder (main sets it)
    controls::save(w.source_input.profiles, target(w, keyboard_mode).profile, controls::default_path(root));
}

// ---- Choosing a key or button (owner thread) ----
struct Capture
{
    W mode{};
    int action{-1};            // waiting for a key or button for this action
    bool wait_release{};       // until every key and button is up, the page ignores the menu keys
    std::array<bool, 256> keys{};
    std::array<bool, 32> buttons{};
};
Capture &capture()
{
    static Capture c;
    return c;
}
bool capturing(W mode)
{
    return capture().action >= 0 && capture().mode == mode;
}
void snapshot(RaceSessionState &w, Capture &c, int slot)
{
    const auto keys = menu_keyboard_bytes(w.startup);
    for (unsigned k = 0; k < 256; ++k)
        c.keys[k] = (keys[k] & 0x80u) != 0;
    for (unsigned b = 0; b < 32; ++b)
        c.buttons[b] = slot >= 0 && controller_button(w, slot, b);
}
// A key down now that was up at the last look (the generic Shift/Ctrl/Alt before their sides).
int new_key(RaceSessionState &w, const Capture &c)
{
    const auto keys = menu_keyboard_bytes(w.startup);
    for (unsigned k = 1; k < 255; ++k)
        if ((keys[k] & 0x80u) != 0 && !c.keys[k])
            return int(k);
    return -1;
}
int new_button(RaceSessionState &w, const Capture &c, int slot)
{
    for (unsigned b = 0; slot >= 0 && b < 32; ++b)
        if (controller_button(w, slot, b) && !c.buttons[b])
            return int(b);
    return -1;
}
bool anything_down(RaceSessionState &w, int slot)
{
    const auto keys = menu_keyboard_bytes(w.startup);
    for (unsigned k = 1; k < 255; ++k)
        if ((keys[k] & 0x80u) != 0)
            return true;
    for (unsigned b = 0; slot >= 0 && b < 32; ++b)
        if (controller_button(w, slot, b))
            return true;
    return false;
}
// Event 2, every frame: the key or button the player presses for the action.
void poll_capture(FrontendState &f, W mode, SourceNavigationPageServices &pages)
{
    auto &c = capture();
    auto &w = f.world();
    const auto t = target(w, mode);
    if (c.wait_release)
    {
        if (!anything_down(w, t.slot))
            c.wait_release = false;
        return;
    }
    if (!capturing(mode))
        return;
    const auto key = new_key(w, c);
    const auto button = mode == controller_mode ? new_button(w, c, t.slot) : -1;
    snapshot(w, c, t.slot);
    if (key == 0x1b) // Escape: no change
    {
        c.action = -1;
        c.wait_release = true;
        return;
    }
    std::uint8_t chosen = 0;
    if (mode == keyboard_mode && key > 0 && key != 0x14 && key != 0x90 && key != 0x91)
        chosen = std::uint8_t(key);
    else if (mode == controller_mode && button >= 0)
        chosen = std::uint8_t(button);
    else
        return;
    for (const auto index : controls::action_bytes(unsigned(c.action)))
        profile_byte(w, t, index) = chosen;
    c.action = -1;
    c.wait_release = true;
    pages.feedback_440880(f, 20); // the value-change sound of the option pages
}

// ---- Texts drawn by the rows ----
void append_value(FrontendState &f, Latin1Text &out, unsigned l, W mode, unsigned action)
{
    auto &w = f.world();
    const auto t = target(w, mode);
    if (mode == controller_mode && controls::uses_stick(t.bank, action))
        out.append(text(l, Text::stick));
    else if (capturing(mode) && capture().action == int(action))
        out.append(text(l, mode == keyboard_mode ? Text::press_key : Text::press_button));
    else if (mode == keyboard_mode)
        append_key_name(out, l, profile_byte(w, t, controls::action_bytes(action)[0]));
    else
        append_button_name(out, l, profile_byte(w, t, controls::action_bytes(action)[0]));
}
std::span<std::uint8_t> compose(FrontendState &f, W id, std::array<std::uint8_t, 192> &buffer)
{
    const auto l = language(f);
    Latin1Text out(buffer);
    if (id - main_text < static_cast<W>(Text::count))
        out.append(text(l, static_cast<Text>(id - main_text)));
    else if (id - list_label < 3u * 0x20u)
    {
        const auto mode = (id - list_label) / 0x20u, action = (id - list_label) % 0x20u;
        out.append(action_label(l, action)).append(separator(l));
        append_value(f, out, l, mode, action);
    }
    else if (id - list_help < 3u * 0x20u)
    {
        const auto mode = (id - list_help) / 0x20u, action = (id - list_help) % 0x20u;
        auto &w = f.world();
        const auto t = target(w, mode);
        if (capturing(mode))
            out.append(text(l, Text::cancel_help));
        else if (mode == controller_mode && t.slot < 0)
            out.append(text(l, Text::no_controller));
        else if (mode == controller_mode && controls::uses_stick(t.bank, action))
            out.append(text(l, Text::stick_help));
        else
            out.append(text(l, mode == keyboard_mode ? Text::keyboard_action_help : Text::controller_action_help));
    }
    else
        throw FormatError("unknown host CONTROLS text identity");
    return out.finish();
}

// ---- Descriptors and pages ----
// One box width for every row: 200 as the Options pages, or the widest row
// with the longest value it can show, plus 16, at the descriptor's font scale.
W row_width(FrontendState &f, W mode)
{
    const auto l = language(f);
    const auto metrics = f.world().ui.fonts.metrics();
    const auto scale = std::bit_cast<float>(source_word(f, 0x488358u + 0x14u));
    double widest = 0;
    const auto measure = [&](auto &&fill) {
        std::array<std::uint8_t, 192> buffer;
        Latin1Text out(buffer);
        fill(out);
        widest = std::max(widest, measure_frontend_text_438910(metrics, out.finish(), scale));
    };
    if (mode == main_mode || mode == confirm_mode)
        for (const auto t : {Text::keyboard_label, Text::controller_label, Text::reset_label, Text::reset_confirm,
                             Text::reset_cancel})
            measure([&](Latin1Text &out) { out.append(text(l, t)); });
    else
        for (unsigned action = 0; action < action_count; ++action)
        {
            const auto row = [&](Latin1Text &out) -> Latin1Text & {
                return out.append(action_label(l, action)).append(separator(l));
            };
            for (const auto t : {Text::press_key, Text::press_button, Text::stick, Text::none})
                measure([&](Latin1Text &out) { row(out).append(text(l, t)); });
            for (const auto key : named_keys())
                measure([&](Latin1Text &out) { append_key_name(row(out), l, key); });
            measure([&](Latin1Text &out) { append_key_name(row(out), l, 0x22); }); // PAGE DOWN
            measure([&](Latin1Text &out) { append_button_name(row(out), l, 31); });
        }
    constexpr double original_width = 200, padding = 16, maximum = 560;
    return static_cast<W>(std::min(maximum, std::max(original_width, std::ceil(widest + padding))));
}
W build_descriptor(FrontendState &f, W mode)
{
    const bool list = binding_mode(mode);
    const auto descriptor = host_address(list                   ? list_descriptor_words
                                         : mode == confirm_mode ? confirm_descriptor_words
                                                                : main_descriptor_words);
    const auto rows = host_address(list ? list_row_words : mode == confirm_mode ? confirm_row_words : main_row_words);
    const auto capacity = list ? list_row_capacity : mode == confirm_mode ? confirm_row_capacity : main_row_capacity;
    for (W i = 0; i < 11; ++i) // same layer, position, scales, style and centring as 488358 (Options)
        source_word(f, descriptor + i * 4u) = source_word(f, 0x488358u + i * 4u);
    source_word(f, descriptor + 0x24u) = row_width(f, mode);
    source_word(f, descriptor + 0x28u) = rows;
    W count = 0;
    const auto row = [&](W id, W label, W help) { write_row(f, rows + 32u * count++, id, label, help); };
    if (mode == confirm_mode)
    {
        row(confirm_reset_row, main_text + W(Text::reset_confirm), main_text + W(Text::reset_confirm_help));
        row(confirm_cancel_row, main_text + W(Text::reset_cancel), main_text + W(Text::reset_cancel_help));
    }
    else if (!list)
    {
        row(keyboard_row, main_text + W(Text::keyboard_label), main_text + W(Text::keyboard_help));
        row(controller_row, main_text + W(Text::controller_label), main_text + W(Text::controller_help));
        row(original_row, 0x54u, 0x55u); // the original CONTROLLER OPTIONS row and help (languagePC.csv)
        row(reset_row, main_text + W(Text::reset_label), main_text + W(Text::reset_help));
    }
    else
        for (W action = 0; action < action_count; ++action)
            row(action, list_label + mode * 0x20u + action, list_help + mode * 0x20u + action);
    for (W i = count; i < capacity; ++i)
        clear_row(f, rows + 32u * i);
    return descriptor;
}
W create_page(FrontendState &f, W key, W mode, SourceNavigationPageServices &pages)
{
    f.shared_platform()->require_owner_thread();
    // As the GRAPHICS page: a 43E000-style page and a 200-byte MenuText child.
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), page_bytes);
    const auto bytes = page_object_bytes(f, page, page_bytes);
    std::fill(bytes.begin(), bytes.end(), std::byte{0});
    constexpr std::array<std::uint8_t, 16> name{'P', 'a', 'g', 'e', 'C', 'o', 'n', 't', 'r', 'o', 'l', 's', 0, 0, 0, 0};
    for (W i = 0; i < 4; ++i)
        source_word(f, host_address(name_words) + i * 4u) =
            W{name[i * 4]} | (W{name[i * 4 + 1]} << 8) | (W{name[i * 4 + 2]} << 16) | (W{name[i * 4 + 3]} << 24);
    set_page_word(f, page, 8, 0);
    set_page_word(f, page, 12, host_controls_page_close);
    set_page_word(f, page, 4, 13); // page class of PageOptions (idle return, 43F6B0)
    set_page_word(f, page, 0, host_address(name_words));
    set_page_word(f, page, 16, host_controls_page_event);
    set_page_word(f, page, mode_offset, mode);
    const auto child = allocate_frontend_page_object_43d470(page_pool(f), 0xc8);
    const auto child_bytes = page_object_bytes(f, child, 0xc8);
    std::fill(child_bytes.begin(), child_bytes.end(), std::byte{0});
    set_page_word(f, child, 12, source_word(f, 0x4794e8));
    set_page_word(f, child, 16, source_word(f, 0x4794ec));
    set_page_word(f, child, 4, 41);
    set_page_word(f, child, 0, 0x488390); // the PE "MenuText" name
    set_page_word(f, child, 8, 0);
    if (initialize_frontend_menu_text_43c860(f, child, build_descriptor(f, mode), pages) == 0)
        throw FormatError("43C860 rejected the host CONTROLS descriptor");
    set_page_word(f, page, 20, child);
    pages.page_event(f, child, 24, 0); // as 454D67/454D72
    pages.page_event(f, child, 22, 0);
    if (mode == confirm_mode)
        pages.page_event(f, child, 28, confirm_cancel_row - 1u); // CANCEL selected (43C980 event 28)
    set_page_word(f, page, 8, key);
    return page;
}
// 43DFA0 range-checks the kind before it calls the factory: this adapter makes
// the CONTROLS page for the Options kind it is given.
constexpr W push_kind = 15;
class ControlsFactory final : public SourcePageFactoryServices
{
    SourceNavigationPageServices &pages_;
    W mode_;

  public:
    ControlsFactory(SourceNavigationPageServices &pages, W mode) : pages_(pages), mode_(mode) {}
    W create_page_43e000(FrontendState &f, W key, W kind) override
    {
        if (kind != push_kind)
            throw std::logic_error("host CONTROLS factory received another page kind");
        return create_page(f, key, mode_, pages_);
    }
};
void push(FrontendState &f, W mode, SourceNavigationPageServices &pages, CampaignScoreMusic &music)
{
    ControlsFactory factory(pages, mode);
    (void)push_frontend_page_43dfa0(f, 0, push_kind, factory, pages, music);
}
} // namespace

bool route_host_controls_option(FrontendState &f, W selection, SourceNavigationPageServices &pages,
                                CampaignScoreMusic &music)
{
    if (selection != 2) // the Options row CONTROLLER OPTIONS, now CONTROLS
        return false;
    push(f, main_mode, pages, music);
    return true;
}
void destroy_host_controls_page(FrontendState &f, W page)
{
    f.shared_platform()->require_owner_thread();
    const auto child = page_word(f, page, 20);
    if (page_word(f, child, 12) != 0x43c970u)
        throw FormatError("host CONTROLS page reached an unreconstructed MenuText destructor identity");
    release_frontend_page_object_43d4c0(page_pool(f), child); // as 454D8E; 43C970 is RET
    set_page_word(f, page, 20, 0);
    capture() = {};
    save(f.world()); // leaving a page keeps the player's controls
}
W dispatch_host_controls_page(FrontendState &f, W page, W event, SourcePageFactoryServices &factory,
                              SourceNavigationPageServices &pages, CampaignScoreMusic &music,
                              SourceMainPageServices &calls)
{
    f.shared_platform()->require_owner_thread();
    const auto mode = page_word(f, page, mode_offset);
    const auto child = page_word(f, page, 20);
    auto &c = capture();
    // While a key or button is chosen, and until it is released, the menu keys are not menu keys.
    const bool busy = capturing(mode) || c.wait_release;
    switch (event)
    {
    case 19: // as 454DA0 event 19: same tiled layout, background and scroll words
        f.source.source_word(0x5ff46c) = 1;
        set_frontend_packed_word_43dd10(f.source, 0x114311);
        f.source.source_word(0x5ff448) = 99;
        f.source.source_word(0x5ff44c) = 0x3e99999a;
        f.source.source_word(0x5ff450) = 0xbf000000;
        (void)calls.menu_text_event(f, child, event, 0);
        return 0;
    case 2:
        if (binding_mode(mode))
            poll_capture(f, mode, pages);
        (void)calls.menu_text_event(f, child, event, 0);
        return 0;
    case 3: { // the title box with 4392B0's 439040 arguments, then the rows
        const auto l = language(f);
        std::array<std::uint8_t, 192> buffer;
        Latin1Text title(buffer);
        title.append(text(l, mode == keyboard_mode     ? Text::keyboard_label
                             : mode == controller_mode ? Text::controller_label
                             : mode == confirm_mode    ? Text::reset_question
                                                       : Text::options_label));
        draw_frontend_box_borrowed_439040(
            f,
            {2, 4, 0x43a00000u, 0x42480000u, {}, {0x3fa00000u, 0xffffffffu, 3, 0, 0x3f800000u, 0x41, 0xffffff10u, 0}},
            title.finish());
        (void)calls.menu_text_event(f, child, event, 0);
        return 0;
    }
    case 20:
        (void)calls.menu_text_event(f, child, event, 0);
        return 0;
    case 11:
    case 12:
        if (!busy)
            (void)calls.menu_text_event(f, child, event, 0);
        return 0;
    case 16: {
        if (busy)
            return 0;
        (void)calls.menu_text_event(f, child, event, 0); // flash and sound
        const auto row = calls.menu_text_event(f, child, 26, 0);
        if (mode == main_mode)
        {
            if (row == keyboard_row)
                push(f, keyboard_mode, pages, music);
            else if (row == controller_row)
                push(f, controller_mode, pages, music);
            else if (row == original_row)
                (void)push_frontend_page_43dfa0(f, 0, 19, factory, pages, music); // as 454E57
            else if (row == reset_row)
                push(f, confirm_mode, pages, music); // asks before resetting
            return 0;
        }
        if (mode == confirm_mode)
        {
            if (row == confirm_reset_row)
            {
                controls::reset(f.world().source_input.profiles);
                pages.feedback_440880(f, 20);
            }
            (void)pop_frontend_page_43eef0(f, pages, music); // back to CONTROLS either way
            return 0;
        }
        auto &w = f.world();
        const auto t = target(w, mode);
        if (row >= action_count || (mode == controller_mode && (t.slot < 0 || controls::uses_stick(t.bank, row))))
            return 0;
        c.mode = mode;
        c.action = int(row);
        snapshot(w, c, t.slot); // keys already down (ENTER) do not count until pressed again
        return 0;
    }
    case 17:
        if (capturing(mode) && mode == keyboard_mode)
        {
            c.action = -1; // ESC: no change
            c.wait_release = true;
            return 0;
        }
        if (busy)
            return 0; // a controller's back button may be the button being chosen
        if (pop_frontend_page_43eef0(f, pages, music) != 0)
            calls.feedback_440890(f, event);
        return 0;
    default:
        break;
    }
    return 0;
}
bool draw_host_controls_text(FrontendState &f, W ecx, W edx, const std::array<W, 11> &stack)
{
    if (!host_text(stack[2]))
        return false;
    std::array<std::uint8_t, 192> buffer;
    SourceFrontendTextCall<8> call{ecx, edx, stack[0], stack[1], {}, {}};
    for (unsigned i = 0; i < 8; ++i)
        call.tail[i] = stack[i + 3];
    draw_frontend_box_borrowed_439040(f, call, compose(f, stack[2], buffer));
    return true;
}
} // namespace sgn::retail
