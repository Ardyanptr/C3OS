// Global state

// Crash / watchdog
volatile uint32_t last_heartbeat = 0;
hw_timer_t* watchdog_timer = NULL;
bool isOnErrorFlag = true;
volatile uint32_t lastTick_wd;

// Board info
String BOARD_ATTACHED = "ESP32-C3";
int BOARD_REV = 4;

// Hardware / system objects
C3OSDisplay display(U8G2_R0, U8X8_PIN_NONE);

OneButton btnUp(BUTTON_UP, true);
OneButton btnDown(BUTTON_DOWN, true);
OneButton btnOK(BUTTON_OK, true);
OneButton btnAction(BUTTON_ACTION, true);

AT24C256 eep;

Settings setting;
PowerManager gPower;
DFRobot_VL53L0X sensor;

RTC_DATA_ATTR boot_mode_t boot_mode = BOOT_NORMAL;

// Application / process state
uint32_t appLastBeat = 0;
uint8_t anrSelect = 0;

bool appRunning = false;
bool anrActive = false;
bool systemUIActive = true;
bool isActionActive = true;

int currentApp = -1;
int anrApp = -1;

// Long-press scroll state
unsigned long longPressScrollLast = 0;
int longPressScrollInterval = 150;
int longPressScrollCount = 0;
bool longPressUpActive = false;
bool longPressDownActive = false;

// Sleep / idle state
uint32_t SLEEP_TIMEOUT;
unsigned long lastActive = 0;
bool isOnSleepMode = false;
bool pendingLockscreen = false;

// Menu content and scroll state
const char* menuItems[] = {
    "WiFi Scan",     "WiFi Connect",    "Settings",       "Brightness",    "Browser",
    "WiFi Sniffer",  "Beacon Spammer",  "Pong",           "Hotspot",       "Ruler",
    "Keyboard Cat",  "WiFi Storm",      "Echo Sniffer",   "IR Blaster",    "Flappy Bird",
    "Factory Reset", "Check Integrity", "Online Story",   "Heap Monitor",  "Stopwatch",
    "BenchMyESP",    "Minecraft",       "Stardew Valley", "Keyboard Emu",  "C3 Burner",
    "WiFi Telnet",   "Doom Legacy",     "File Manager",   "Store Manager", "Timer",
    "Update",        "Radar Maker",     "Prism Engine",   "Crash Manager", "C3VM Lite", "C3 Mind", "Troops", "CHIP-8", "Online Player"};

constexpr int builtinCount = sizeof(menuItems) / sizeof(menuItems[0]);
static Prism::Link shortcutLinks[Prism::MaxSlots];
static int menuCount = builtinCount;

unsigned long scrollStartTime = 0;
int SCROLL_DURATION = sysConfig.scroll_duration;

int menuIndex = 0;
float menuScrollOffset = 0;
int targetScrollOffset = 0;

bool isScrolling = false;
static bool menuFocusAnimating = false;
static unsigned long menuFocusStart = 0;
bool isGUIActive = true;

bool menuEntranceRequested = false;

// Menu rendering state
constexpr int MENU_TOP = 10;
constexpr int MENU_ROW_HEIGHT = 13;
constexpr int MENU_MAX_ROWS = 3;

static int menuVisibleRows() {
    const int configured = sysConfig.draw_count;
    return configured > 0 ? min(configured, MENU_MAX_ROWS) : MENU_MAX_ROWS;
}

using DesktopUI::Icon;
static constexpr Icon menuIcons[] = {
    Icon::Network, Icon::Network,  Icon::Settings, Icon::Settings, Icon::Network, Icon::Network,
    Icon::Network, Icon::Game,     Icon::Network,  Icon::Tool,     Icon::Game,    Icon::Network,
    Icon::Network, Icon::Tool,     Icon::Game,     Icon::Settings, Icon::Tool,    Icon::Text,
    Icon::Chart,   Icon::Clock,    Icon::Chart,    Icon::Game,     Icon::Game,    Icon::Terminal,
    Icon::Chart,   Icon::Terminal, Icon::Game,     Icon::Folder,   Icon::Folder,  Icon::Clock,
    Icon::Tool,    Icon::Chart,    Icon::Grid,     Icon::Text,     Icon::Terminal, Icon::Text, Icon::Tool, Icon::Game, Icon::Network};
static_assert(sizeof(menuIcons) / sizeof(menuIcons[0]) == builtinCount,
              "Each launcher entry needs an icon");

// Reserved state (declared but not read anywhere yet)
static unsigned long lastTick = 0;
const int visibleItem = sysConfig.visible_items;
const int NOTIFICATION_DURATION = 2000;
unsigned long notificationStart = 0;
int targetMenuIndex = 0;
bool notificationActive = false;
bool isEjected = false;
int lastSelectedIndex = -1;
String notificationText = "";
