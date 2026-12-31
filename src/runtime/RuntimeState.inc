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

using DesktopUI::Icon;
enum class Category : uint8_t { WiFi, Wireless, Games, Media, Tools, Dev, System, Pinned, Count };

struct LauncherCategory {
    const char* label;
    Icon icon;
};

static constexpr LauncherCategory categories[] = {
    {"WiFi", Icon::Network}, {"Wireless", Icon::Tool}, {"Games", Icon::Game},
    {"Media", Icon::Text}, {"Tools", Icon::Clock}, {"Dev", Icon::Terminal},
    {"System", Icon::Settings}, {"Pinned", Icon::Folder},
};
constexpr int categoryCount = static_cast<int>(Category::Count);
static_assert(sizeof(categories) / sizeof(categories[0]) == categoryCount,
              "Each category needs a label and icon");

struct LauncherApp {
    const char* label;
    Icon icon;
    Category category;
};

// Keep the index aligned with appTable for running apps and saved state.
static constexpr LauncherApp launcherApps[] = {
    {"WiFi Scan", Icon::Network, Category::WiFi},
    {"WiFi Connect", Icon::Network, Category::WiFi},
    {"Settings", Icon::Settings, Category::System},
    {"Brightness", Icon::Settings, Category::System},
    {"Browser", Icon::Network, Category::Media},
    {"WiFi Sniffer", Icon::Network, Category::Wireless},
    {"Beacon Spammer", Icon::Network, Category::Wireless},
    {"Pong", Icon::Game, Category::Games},
    {"Hotspot", Icon::Network, Category::WiFi},
    {"Ruler", Icon::Tool, Category::Tools},
    {"Keyboard Cat", Icon::Game, Category::Games},
    {"WiFi Storm", Icon::Network, Category::Wireless},
    {"Echo Sniffer", Icon::Network, Category::Wireless},
    {"IR Blaster", Icon::Tool, Category::Wireless},
    {"Flappy Bird", Icon::Game, Category::Games},
    {"Factory Reset", Icon::Settings, Category::System},
    {"Check Integrity", Icon::Tool, Category::System},
    {"Online Story", Icon::Text, Category::Media},
    {"Heap Monitor", Icon::Chart, Category::Dev},
    {"Stopwatch", Icon::Clock, Category::Tools},
    {"BenchMyESP", Icon::Chart, Category::Dev},
    {"Minecraft", Icon::Game, Category::Games},
    {"Stardew Valley", Icon::Game, Category::Games},
    {"Keyboard Emu", Icon::Terminal, Category::Tools},
    {"C3 Burner", Icon::Chart, Category::Dev},
    {"WiFi Telnet", Icon::Terminal, Category::WiFi},
    {"Doom Legacy", Icon::Game, Category::Games},
    {"File Manager", Icon::Folder, Category::Tools},
    {"Store Manager", Icon::Folder, Category::Tools},
    {"Timer", Icon::Clock, Category::Tools},
    {"Update", Icon::Tool, Category::System},
    {"Radar Maker", Icon::Chart, Category::Tools},
    {"Prism Engine", Icon::Grid, Category::Dev},
    {"Crash Manager", Icon::Text, Category::System},
    {"C3VM Lite", Icon::Terminal, Category::Dev},
    {"C3 Mind", Icon::Text, Category::Dev},
    {"Troops", Icon::Tool, Category::System},
    {"CHIP-8", Icon::Game, Category::Games},
    {"Online Player", Icon::Network, Category::Media},
};
constexpr int builtinCount = sizeof(launcherApps) / sizeof(launcherApps[0]);
static Prism::Link shortcutLinks[Prism::MaxSlots];
static int shortcutCount = 0;
static Category openCategory = Category::Count;
static int categoryIndex = 0;
static int categoryApps[builtinCount + Prism::MaxSlots];
static int categoryAppCount = 0;
static int categoryRow = 0;

unsigned long scrollStartTime = 0;
int SCROLL_DURATION = sysConfig.scroll_duration;

int menuIndex = 0;
float menuScrollOffset = 0;
int targetScrollOffset = 0;

bool isScrolling = false;
static bool menuFocusAnimating = false;
static unsigned long menuFocusStart = 0;

bool menuEntranceRequested = false;

// Menu rendering state
constexpr int MENU_TOP = 10;
constexpr int MENU_ROW_HEIGHT = 13;
constexpr int MENU_MAX_ROWS = 3;

static int menuVisibleRows() {
    const int configured = sysConfig.draw_count;
    return configured > 0 ? min(configured, MENU_MAX_ROWS) : MENU_MAX_ROWS;
}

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
