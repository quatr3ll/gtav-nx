#include "gtav_cheat_menu.h"

#include "game_menu.h"
#include "gtav_cheats.h"
#include "menu/switch_buttons.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_drawer.h>
#if REX_PLATFORM_SWITCH
#include <rex/ui/switch_imgui_input.h>
#endif
#include <rex/ui/keybinds.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/windowed_app_context.h>

#include <deque>
#include <mutex>
#include <utility>
#include <vector>

REXCVAR_DEFINE_BOOL(gtav_debug_menu, false, "GTAV",
                    "Test builds: the test places and the place to the log on the game menu's Cheats tab");

namespace {

using Setting = blur::GameMenuDialog::Setting;

constexpr int kRussian = 6;

struct Text {
  const char* en;
  const char* ru;
};

struct Item {
  Text label;
  std::string command;
};

std::mutex g_mutex;
std::deque<std::string> g_commands;
rex::ui::WindowInputListener* g_input = nullptr;

const Text kCodeHelp = {
    "The game's own Xbox 360 cheat code, entered for you: the game applies it by its own rules, as when typed on "
    "the pad",
    "Код игры с Xbox 360, введённый за вас: игра включает его по своим правилам, как при вводе с пульта"};
const Text kTrainerHelp = {"As in the PC trainers, by the rules of the game's codes: refused when they would be",
                           "Как в трейнерах для ПК, по правилам кодов игры: нельзя там, где нельзя коды"};
const Text kCharacterHelp = {
    "Free roam only, when the game's character wheel would allow a switch; the hero waits unseen and comes back "
    "before a mission, a save, an arrest and on the character wheel, and takes a death in your place",
    "Только в свободной игре и когда игра разрешила бы колесо героев; герой ждёт невидимым и возвращается перед "
    "миссией, сохранением, арестом и по колесу героев, а смерть забирает на себя"};
const Text kHeroHelp = {
    "The hero as he was: clothes, weapons, health; what the character picked up or spent stays with the character",
    "Герой как был: одежда, оружие, здоровье; подобранное и потраченное персонажем к герою не переходит"};
const Text kToggleHelp = {"Holds until turned off, the game restarts or the rules of the game's codes end it (missions)",
                          "Действует, пока не выключить, не перезапустить игру или правила кодов игры не снимут (миссии)"};

Setting Row(bool ru, Text label, std::string key, Text help, const std::vector<Item>& items, bool instant = false) {
  Setting s;
  s.label = ru ? label.ru : label.en;
  s.key = std::move(key);
  s.help = ru ? help.ru : help.en;
  s.action = true;
  s.instant = instant;
  s.always_in_file = false;
  for (const Item& item : items)
    s.choices.push_back({ru ? item.label.ru : item.label.en, item.command, ""});
  return s;
}

Setting Toggle(bool ru, Text label, std::string key, const std::string& command) {
  return Row(ru, label, std::move(key), kToggleHelp,
             {{{"Off", "Выкл."}, command + " 0"}, {{"On", "Вкл."}, command + " 1"}}, true);
}

void AddTestRows(std::vector<Setting>& rows, bool ru) {
  const Text help = {"Test builds: the run is not marked as a cheat", "Тестовые сборки: читом не отмечается"};
  rows.push_back(Row(ru, {"Test: places", "Проверка: точки"}, "gtav_cheat_test_tp", help,
                     {{{"Downtown square", "Центр, площадь"}, "tp 195 -933 31 351"},
                      {{"Downtown road", "Центр, дорога"}, "tp 229.5 -980.5 29.5 352"},
                      {{"Night street of the bench", "Ночная улица из замера"}, "tp 273.9 -1832.4 26.9 351"},
                      {{"Desert bushes", "Пустыня, кусты"}, "tp 1747 3273 41.3 180"},
                      {{"Franklin's aunt's house, mirror", "Дом Франклина, зеркало"}, "tp -16.5 -1437.5 31.1"},
                      {{"Wires at the Grove Street station", "Провода у заправки, Гроув-стрит"}, "tp -50 -1780 31 135"}}));
  rows.push_back(Row(ru, {"Test: place to the log", "Проверка: место в журнал"}, "gtav_cheat_test_pos", help,
                     {{{"Write", "Записать"}, "pos"}}));
}

void Rows(std::vector<Setting>& rows, int language_row, const std::string&) {
  const bool ru = language_row == kRussian;
  rows.clear();
  rows.push_back(Row(ru, {"Teleport", "Телепорт"}, "gtav_cheat_teleport",
                     {"To the marker: set a waypoint on the pause map first; in a vehicle, the vehicle goes too; by the "
                      "rules of the game's codes",
                      "К метке: сначала поставьте метку на карте паузы; в машине переносит вместе с ней; по правилам "
                      "кодов игры"},
                     {{{"To the map marker", "К метке на карте"}, "waypoint"},
                      {{"Michael's house", "Дом Майкла"}, "go -820.0 177.0 71.7 290"},
                      {{"Franklin's aunt's house, Strawberry", "Дом Франклина, Строберри"}, "go -15.3 -1445.2 30.7 0"},
                      {{"Franklin's house, Vinewood Hills", "Дом Франклина, Вайнвуд-Хиллз"}, "go 9.1 543.2 175.8 150"},
                      {{"Trevor's trailer", "Трейлер Тревора"}, "go 1975.0 3812.3 32.5 30"},
                      {{"Los Santos airport", "Аэропорт Лос-Сантоса"}, "go -1336.0 -3044.0 13.9"},
                      {{"Pier, Ferris wheel", "Пирс, колесо обозрения"}, "go -1670.7 -1125.0 13.0"},
                      {{"Vanilla Unicorn", "Ванилла Юникорн"}, "go 130.9 -1302.6 29.3 30"},
                      {{"Elysian Island", "Остров Элизиан"}, "go 374.5 -2715.7 6.3 90"},
                      {{"Mount Chiliad", "Гора Чилиад"}, "go 425.4 5614.3 766.5"},
                      {{"Fort Zancudo", "Форт-Занкудо"}, "go -2047.4 3132.1 32.8"},
                      {{"Sandy Shores airfield", "Аэродром Сэнди-Шорс"}, "go 1747.0 3273.7 41.1"},
                      {{"McKenzie airfield", "Аэродром Маккензи"}, "go 2121.7 4796.3 41.1"},
                      {{"Wind farm", "Ветряки"}, "go 2354.0 1830.3 101.1"},
                      {{"Chumash", "Чумаш"}, "go -3192.6 1100.0 20.2"}}));
  rows.push_back(Toggle(ru, {"Always invincible", "Бессмертие навсегда"}, "gtav_cheat_god", "god"));
  rows.push_back(Toggle(ru, {"Infinite ammo", "Бесконечные патроны"}, "gtav_cheat_ammo", "ammo"));
  rows.push_back(Toggle(ru, {"Never wanted", "Без розыска"}, "gtav_cheat_never_wanted", "neverwanted"));
  rows.push_back(Row(ru, {"Player: game codes", "Игрок: коды игры"}, "gtav_cheat_player", kCodeHelp,
                     {{{"Invincibility, 5 minutes", "Бессмертие на 5 минут"}, "code INVINCIBILITY"},
                      {{"Max health and armor", "Здоровье и броня"}, "code HEALTH_ARMOR"},
                      {{"Recharge special ability", "Зарядить способность"}, "code ABILITY"},
                      {{"Fast run", "Быстрый бег"}, "code FAST_RUN"},
                      {{"Fast swim", "Быстрое плавание"}, "code FAST_SWIM"},
                      {{"Super jump", "Суперпрыжок"}, "code SUPER_JUMP"},
                      {{"Parachute", "Парашют"}, "code PARACHUTE"},
                      {{"Skyfall", "Падение с неба"}, "code SKYFALL"},
                      {{"Drunk mode", "Опьянение"}, "code DRUNK"}}));
  rows.push_back(Row(ru, {"Weapons: game codes", "Оружие: коды игры"}, "gtav_cheat_weapons", kCodeHelp,
                     {{{"Weapons and ammo", "Оружие и патроны"}, "code WEAPONS"},
                      {{"Explosive ammo", "Взрывные пули"}, "code EXPLOSIVE_AMMO"},
                      {{"Flaming bullets", "Огненные пули"}, "code FLAMING_BULLETS"},
                      {{"Explosive melee", "Взрывные удары"}, "code EXPLOSIVE_MELEE"},
                      {{"Slow motion aim", "Замедление при прицеливании"}, "code SLOWMO_AIM"}}));
  rows.push_back(Row(ru, {"Vehicles: game codes", "Транспорт: коды игры"}, "gtav_cheat_code_vehicles", kCodeHelp,
                     {{{"Buzzard", "Buzzard"}, "code BUZZARD"},
                      {{"Comet", "Comet"}, "code COMET"},
                      {{"Sanchez", "Sanchez"}, "code SANCHEZ"},
                      {{"Trashmaster", "Trashmaster"}, "code TRASHMASTER"},
                      {{"Limo", "Limo"}, "code LIMO"},
                      {{"Stunt plane", "Трюковой самолёт"}, "code STUNT_PLANE"},
                      {{"Caddy", "Caddy"}, "code CADDY"},
                      {{"Rapid GT", "Rapid GT"}, "code RAPID_GT"},
                      {{"Duster", "Duster"}, "code DUSTER"},
                      {{"PCJ-600", "PCJ-600"}, "code PCJ600"},
                      {{"BMX", "BMX"}, "code BMX"}}));
  rows.push_back(Row(ru, {"Vehicles", "Транспорт"}, "gtav_cheat_vehicles", kTrainerHelp,
                     {{{"Nearest car", "Ближайшая машина"}, "car"},
                      {{"Adder", "Adder"}, "spawn ADDER"},
                      {{"Entity XF", "Entity XF"}, "spawn ENTITYXF"},
                      {{"Cheetah", "Cheetah"}, "spawn CHEETAH"},
                      {{"Infernus", "Infernus"}, "spawn INFERNUS"},
                      {{"Banshee", "Banshee"}, "spawn BANSHEE"},
                      {{"Sultan", "Sultan"}, "spawn SULTAN"},
                      {{"Dominator", "Dominator"}, "spawn DOMINATOR"},
                      {{"Bati 801", "Bati 801"}, "spawn BATI"},
                      {{"Akuma", "Akuma"}, "spawn AKUMA"},
                      {{"Police cruiser", "Полиция"}, "spawn POLICE"},
                      {{"Ambulance", "Скорая"}, "spawn AMBULANCE"},
                      {{"Fire truck", "Пожарная"}, "spawn FIRETRUK"},
                      {{"Taxi", "Такси"}, "spawn TAXI"},
                      {{"Bus", "Автобус"}, "spawn BUS"},
                      {{"Rhino tank", "Танк Rhino"}, "spawn RHINO"},
                      {{"Lazer jet", "Истребитель Lazer"}, "spawn LAZER"},
                      {{"Frogger helicopter", "Вертолёт Frogger"}, "spawn FROGGER"},
                      {{"Cargobob", "Cargobob"}, "spawn CARGOBOB"}}));
  rows.push_back(Row(ru, {"Vehicle", "Машина"}, "gtav_cheat_vehicle", kTrainerHelp,
                     {{{"Repair and wash", "Починить и помыть"}, "repair"}}));
  rows.push_back(Row(ru, {"Character: law and army", "Персонаж: закон и армия"}, "gtav_cheat_character_law",
                     kCharacterHelp,
                     {{{"Police officer", "Полицейский"}, "character s_m_y_cop_01"},
                      {{"Policewoman", "Полицейская"}, "character s_f_y_cop_01"},
                      {{"Sheriff's deputy", "Помощник шерифа"}, "character s_m_y_sheriff_01"},
                      {{"Sheriff's deputy, woman", "Помощница шерифа"}, "character s_f_y_sheriff_01"},
                      {{"Highway patrol", "Дорожная полиция"}, "character s_m_y_hwaycop_01"},
                      {{"SWAT", "Спецназ"}, "character s_m_y_swat_01"},
                      {{"FIB agent", "Агент FIB"}, "character s_m_m_fiboffice_01"},
                      {{"IAA agent", "Агент IAA"}, "character s_m_m_ciasec_01"},
                      {{"Park ranger", "Егерь"}, "character s_m_y_ranger_01"},
                      {{"Prison guard", "Тюремный охранник"}, "character s_m_m_prisguard_01"},
                      {{"Security guard", "Охранник"}, "character s_m_m_security_01"},
                      {{"Paramedic", "Фельдшер"}, "character s_m_m_paramedic_01"},
                      {{"Firefighter", "Пожарный"}, "character s_m_y_fireman_01"},
                      {{"Lifeguard", "Спасатель"}, "character s_m_y_baywatch_01"},
                      {{"Coast guard", "Береговая охрана"}, "character s_m_y_uscg_01"},
                      {{"Marine", "Морпех"}, "character s_m_y_marine_03"},
                      {{"Army mechanic", "Армейский механик"}, "character s_m_y_armymech_01"},
                      {{"Merryweather", "Merryweather"}, "character s_m_y_blackops_01"},
                      {{"Pilot", "Пилот"}, "character s_m_m_pilot_02"}}));
  rows.push_back(Row(ru, {"Character: gangs", "Персонаж: банды"}, "gtav_cheat_character_gangs", kCharacterHelp,
                     {{{"Ballas", "Баллас"}, "character g_m_y_ballaorig_01"},
                      {{"Ballas, woman", "Баллас, девушка"}, "character g_f_y_ballas_01"},
                      {{"Families", "Фэмилис"}, "character g_m_y_famca_01"},
                      {{"Vagos", "Вагос"}, "character g_m_y_mexgoon_01"},
                      {{"Vagos, woman", "Вагос, девушка"}, "character g_f_y_vagos_01"},
                      {{"Aztecas", "Ацтекас"}, "character g_m_y_azteca_01"},
                      {{"Lost MC", "Lost MC"}, "character g_m_y_lost_01"},
                      {{"Marabunta Grande", "Марабунта Гранде"}, "character g_m_y_salvagoon_01"},
                      {{"Korean gang", "Корейская банда"}, "character g_m_y_korean_01"},
                      {{"Triads", "Триады"}, "character g_m_m_chigoon_01"},
                      {{"Armenian mob", "Армянская мафия"}, "character g_m_m_armgoon_01"},
                      {{"Robber", "Грабитель"}, "character s_m_y_robber_01"},
                      {{"Prisoner", "Заключённый"}, "character s_m_y_prisoner_01"}}));
  rows.push_back(Row(ru, {"Character: city people", "Персонаж: горожане"}, "gtav_cheat_character_people",
                     kCharacterHelp,
                     {{{"Businessman", "Бизнесмен"}, "character a_m_m_business_01"},
                      {{"Businesswoman", "Бизнесвумен"}, "character a_f_y_business_01"},
                      {{"Hipster", "Хипстер"}, "character a_m_y_hipster_01"},
                      {{"Hipster, woman", "Хипстерша"}, "character a_f_y_hipster_01"},
                      {{"Beach guy", "Парень с пляжа"}, "character a_m_y_beach_01"},
                      {{"Beach girl", "Девушка с пляжа"}, "character a_f_y_beach_01"},
                      {{"Bodybuilder", "Качок"}, "character a_m_y_musclbeac_01"},
                      {{"Tourist", "Турист"}, "character a_m_m_tourist_01"},
                      {{"Tourist, woman", "Туристка"}, "character a_f_y_tourist_01"},
                      {{"Skater", "Скейтер"}, "character a_m_y_skater_01"},
                      {{"Surfer", "Сёрфер"}, "character a_m_y_surfer_01"},
                      {{"Runner", "Бегун"}, "character a_m_y_runner_01"},
                      {{"Fitness girl", "Фитнес"}, "character a_f_y_fitness_01"},
                      {{"Golfer", "Гольфист"}, "character a_m_y_golfer_01"},
                      {{"Hillbilly", "Деревенщина"}, "character a_m_m_hillbilly_01"},
                      {{"Farmer", "Фермер"}, "character a_m_m_farmer_01"},
                      {{"Tramp", "Бродяга"}, "character a_m_o_tramp_01"},
                      {{"Builder", "Строитель"}, "character s_m_y_construct_01"},
                      {{"Dock worker", "Докер"}, "character s_m_y_dockwork_01"},
                      {{"Chef", "Повар"}, "character s_m_y_chef_01"},
                      {{"Doctor", "Врач"}, "character s_m_m_doctor_01"},
                      {{"Street performer", "Уличный артист"}, "character s_m_m_strperf_01"}}));
  rows.push_back(Row(ru, {"Character: special", "Персонаж: особые"}, "gtav_cheat_character_special",
                     kCharacterHelp,
                     {{{"Lamar", "Ламар"}, "character ig_lamardavis"},
                      {{"Lester", "Лестер"}, "character ig_lestercrest"},
                      {{"Stretch", "Стретч"}, "character ig_stretch"},
                      {{"Wade", "Уэйд"}, "character ig_wade"},
                      {{"Ron", "Рон"}, "character ig_nervousron"},
                      {{"Jimmy", "Джимми"}, "character ig_jimmydisanto"},
                      {{"Amanda", "Аманда"}, "character ig_amandatownley"},
                      {{"Tracey", "Трейси"}, "character ig_tracydisanto"},
                      {{"Dave Norton", "Дэйв Нортон"}, "character ig_davenorton"},
                      {{"Steve Haines", "Стив Хейнс"}, "character ig_stevehains"},
                      {{"Chef", "Шеф"}, "character ig_chef"},
                      {{"Mani", "Мани"}, "character u_m_y_mani"},
                      {{"Jesus", "Иисус"}, "character u_m_m_jesus_01"},
                      {{"Impotent Rage", "Импотентная Ярость"}, "character u_m_y_imporage"},
                      {{"Pogo the Monkey", "Обезьяна Пого"}, "character u_m_y_pogo_01"},
                      {{"Epsilonist", "Эпсилонист"}, "character a_m_y_epsilon_01"},
                      {{"Clown", "Клоун"}, "character s_m_y_clown_01"},
                      {{"Mime", "Мим"}, "character s_m_y_mime"},
                      {{"Alien", "Пришелец"}, "character s_m_m_movalien_01"},
                      {{"Astronaut", "Астронавт"}, "character s_m_m_movspace_01"},
                      {{"Zombie", "Зомби"}, "character u_m_y_zombie_01"}}));
  rows.push_back(Row(ru, {"Character: hero", "Персонаж: герой"}, "gtav_cheat_character_hero", kHeroHelp,
                     {{{"Back to the hero", "Вернуть героя"}, "hero"}}));
  rows.push_back(Row(ru, {"Wanted level", "Розыск"}, "gtav_cheat_wanted",
                     {"Lower and raise: the game's own Xbox 360 codes, by its rules; clear: as in the PC trainers",
                      "Меньше и больше: коды игры с Xbox 360, по её правилам; снять: как в трейнерах для ПК"},
                     {{{"Lower, game code", "Меньше, код игры"}, "code WANTED_DOWN"},
                      {{"Raise, game code", "Больше, код игры"}, "code WANTED_UP"},
                      {{"Clear", "Снять"}, "wanted"}}));
  rows.push_back(Row(ru, {"Weather", "Погода"}, "gtav_cheat_weather",
                     {"The game's: its own weather changes again", "Как в игре: погода снова меняется сама"},
                     {{{"The game's", "Как в игре"}, "weathergame"},
                      {{"Extra sunny", "Ясно"}, "weather EXTRASUNNY"},
                      {{"Clear", "Безоблачно"}, "weather CLEAR"},
                      {{"Clouds", "Облачно"}, "weather CLOUDS"},
                      {{"Overcast", "Пасмурно"}, "weather OVERCAST"},
                      {{"Rain", "Дождь"}, "weather RAIN"},
                      {{"Thunder", "Гроза"}, "weather THUNDER"},
                      {{"Fog", "Туман"}, "weather FOGGY"},
                      {{"Smog", "Смог"}, "weather SMOG"},
                      {{"Snow", "Снег"}, "weather SNOW"},
                      {{"Light snow", "Лёгкий снег"}, "weather SNOWLIGHT"},
                      {{"Blizzard", "Метель"}, "weather BLIZZARD"},
                      {{"Christmas", "Рождество"}, "weather XMAS"}}));
  rows.push_back(Row(ru, {"Time", "Время"}, "gtav_cheat_time", {"The clock runs on", "Часы идут дальше"},
                     {{{"00:00", "00:00"}, "hour 0"},
                      {{"03:00", "03:00"}, "hour 3"},
                      {{"06:00", "06:00"}, "hour 6"},
                      {{"09:00", "09:00"}, "hour 9"},
                      {{"12:00", "12:00"}, "hour 12"},
                      {{"15:00", "15:00"}, "hour 15"},
                      {{"18:00", "18:00"}, "hour 18"},
                      {{"21:00", "21:00"}, "hour 21"}}));
  rows.push_back(Row(ru, {"Stop the clock", "Остановить время"}, "gtav_cheat_freeze_time",
                     {"Holds until turned off or the game restarts", "Действует, пока не выключить или не перезапустить игру"},
                     {{{"Off", "Выкл."}, "freezetime 0"}, {{"On", "Вкл."}, "freezetime 1"}}, true));
  rows.push_back(Row(ru, {"World: game codes", "Мир: коды игры"}, "gtav_cheat_world", kCodeHelp,
                     {{{"Change weather", "Сменить погоду"}, "code WEATHER"},
                      {{"Slow motion", "Замедление"}, "code SLOWMO"},
                      {{"Moon gravity", "Лунная гравитация"}, "code MOON_GRAVITY"},
                      {{"Slidey cars", "Скользкие машины"}, "code SLIDEY_CARS"}}));
  rows.push_back(Row(ru, {"Money", "Деньги"}, "gtav_cheat_money",
                     {"Added to the current character's money, saved with the game; by the rules of the game's codes",
                      "Добавляет деньги текущему герою, они сохраняются с игрой; по правилам кодов игры"},
                     {{{"+$100,000", "+$100 000"}, "money 100000"}, {{"+$1,000,000", "+$1 000 000"}, "money 1000000"}}));
  if (REXCVAR_GET(gtav_debug_menu))
    AddTestRows(rows, ru);
}

blur::GameMenuTab Tab(int language_row) {
  const bool b_confirm = gtav::menu::ButtonsByPosition() && !gtav::menu::SwapMenuAcceptCancel();
  if (language_row == kRussian) {
    return {"Чит-меню",
            b_confirm ? "Вверх/вниз: выбор   Влево/вправо: вариант   B: выполнить   L/R: вкладки   +: закрыть"
                      : "Вверх/вниз: выбор   Влево/вправо: вариант   A: выполнить   L/R: вкладки   +: закрыть"};
  }
  return {"Cheats",
          b_confirm ? "Up/Down: choose   Left/Right: option   B: do it   L/R: tabs   +: close"
                    : "Up/Down: choose   Left/Right: option   A: do it   L/R: tabs   +: close"};
}

std::string Value(const Setting& row) {
  const std::string& raw = row.choices.front().raw;
  const std::string command = raw.substr(0, raw.find(' '));
  return command + (gtav::cheats::ToggleOn(command) ? " 1" : " 0");
}

void Queue(const std::string& command) {
  std::lock_guard lock(g_mutex);
  g_commands.push_back(command);
  REXLOG_INFO("[cheat menu] {}", command);
}

rex::ui::VirtualKey KeyOf(const std::string& name) {
  using rex::ui::VirtualKey;
  if (name == "F8") return VirtualKey::kF8;
  if (name == "UP") return VirtualKey::kUp;
  if (name == "DOWN") return VirtualKey::kDown;
  if (name == "LEFT") return VirtualKey::kLeft;
  if (name == "RIGHT") return VirtualKey::kRight;
  if (name == "ENTER") return VirtualKey::kReturn;
  if (name == "ESCAPE") return VirtualKey::kEscape;
  if (name == "PAGEUP") return VirtualKey::kPrior;
  if (name == "PAGEDOWN") return VirtualKey::kNext;
  return VirtualKey::kNone;
}

}  // namespace

void GtavInstallCheatMenu(rex::ui::ImGuiDrawer* drawer) {
  g_input = drawer;
#if REX_PLATFORM_SWITCH
  rex::ui::nx::SetUiConfirmByPosition(gtav::menu::ButtonsByPosition() && !gtav::menu::SwapMenuAcceptCancel());
#endif
  blur::SetGameMenuRows(Rows);
  blur::SetGameMenuTab(Tab);
  blur::SetGameMenuValue(Value);
  blur::SetGameMenuCommand(Queue);
}

std::string GtavTakeMenuCommand() {
  std::lock_guard lock(g_mutex);
  if (g_commands.empty())
    return {};
  std::string command = std::move(g_commands.front());
  g_commands.pop_front();
  return command;
}

void GtavMenuKey(const std::string& name) {
  const rex::ui::VirtualKey key = KeyOf(name);
  rex::ui::WindowedAppContext* app = rex::Runtime::instance()->app_context();
  if (key == rex::ui::VirtualKey::kNone || !app || !g_input)
    return;
  app->CallInUIThread([key] {
    rex::ui::KeyEvent down(nullptr, key, 1, false, false, false, false, false);
    if (!rex::ui::ProcessKeyEvent(down))
      g_input->OnKeyDown(down);
    rex::ui::KeyEvent up(nullptr, key, 1, true, false, false, false, false);
    g_input->OnKeyUp(up);
  });
}
