#include "menu_equip.h"

#include "alchemax_almanac.h"
#include "bestiary.h"

#include <fstream>
#include <map>
#include "overlay/overlay_manager.h"
#include <string>
#include <set>
#include <algorithm>
#include <utility>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <vector>

#include <smmintrin.h>

#include "game_call.h"
#include "menu_equip_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::menuequip
{
namespace
{

// Game functions.
constexpr uint32_t kStateMachineSetState = 0x0028EDE0u;
constexpr uint32_t kMenuChoiceDim = 0x0029C130u;
constexpr uint32_t kGridCursorInput = 0x0028E170u;
constexpr uint32_t kUiSetWidgetAlpha = 0x002907A0u;
constexpr uint32_t kUiFadeWidgetAlpha = 0x00290690u;
constexpr uint32_t kUiFadeWidgetColor = 0x002904E0u;
constexpr uint32_t kUiMoveWidgetUniform = 0x00290F50u;
constexpr uint32_t kCandidatesFill = 0x0029E290u;
constexpr uint32_t kItemIsEquippableBy = 0x003D4750u;
constexpr uint32_t kSlotSelectState = 0x002B7610u;
constexpr uint32_t kMenuGetCursorIndex = 0x0029FA80u;
constexpr uint32_t kPartyGetSlotChara = 0x003C2FB0u;
constexpr uint32_t kStateFlagTest = 0x003CCD70u;
constexpr uint32_t kSetPartyEquipIcon = 0x0029EC60u;
constexpr uint32_t kSetWidgetsVisible = 0x00291110u;
constexpr uint32_t kSetWidgetVisible = 0x00290010u;
constexpr uint32_t kShowCharaStats = 0x0029BB00u;
constexpr uint32_t kCharaIconsLayout = 0x0029AD30u;
constexpr uint32_t kSoundPlay = 0x001B9520u;
constexpr uint32_t kUiSetTextString = 0x0028F510u;
constexpr uint32_t kFadeSequenceStep = 0x002B9240u;
constexpr uint32_t kItemGridState = 0x002B1E10u;
constexpr uint32_t kInvMoveItem = 0x003C5B10u;
constexpr uint32_t kItemPageRefresh = 0x002A03D0u;
constexpr uint32_t kPlayMenuSe = 0x00289EF0u;
constexpr uint32_t kPartyCursorCallback = 0x002BA060u;

// Where the calls of interest return to.
constexpr uint32_t kFromSlotToChoice = 0x002B7898u;   // 0x58 going to 0x5A.
constexpr uint32_t kFromChoiceOpen = 0x002B735Cu;     // 0x5A going to 0x5B.
constexpr uint32_t kFromReturnToChoice = 0x002B5DACu; // 0x61 going to 0x5B.
constexpr uint32_t kFromDimSlots = 0x002B72ACu;       // Unequip dimmed, a slot not the fourth.
constexpr uint32_t kFromDimEmpty = 0x002B732Cu;       // Unequip dimmed, the fourth slot empty.
constexpr uint32_t kFromDimChange = 0x002B72F8u;      // Change dimmed: a story lock.
constexpr uint32_t kFromChoiceInput = 0x002B6B5Cu;
constexpr uint32_t kFromChoiceShow = 0x002B6BA8u;
constexpr uint32_t kFromFillCheck = 0x0029E478u;

constexpr uint32_t kFromSlotBack = 0x002B7828u;       // 0x58 going to 0x59.
constexpr uint32_t kFromMemberInput = 0x002BA8C0u;    // The Allies screen's characters.
constexpr uint32_t kFromMemberChosen = 0x002BA9ACu;   // 0x4B going to 0x4E.
constexpr uint32_t kFromMemberBack = 0x002BA98Cu;     // 0x4B going to 0x4C.
constexpr uint32_t kFromCommandsOpen = 0x002BA028u;   // 0x4E going to 0x4F.
constexpr uint32_t kFromCommandsShow = 0x002B9798u;   // 0x4F showing its window.
constexpr uint32_t kFromCommandsInput = 0x002B9850u;
constexpr uint32_t kFromSlotsFlash = 0x002B79F0u;     // 0x57 flashing "Equipment".
constexpr uint32_t kFromAbilitiesFlash = 0x002B4B94u; // 0x6A flashing "Abilities".
constexpr uint32_t kFromSwapFlash = 0x002B9110u;      // 0x51 flashing "Swap Allies".
constexpr uint32_t kCommandsFirst = 0x002B9720u;      // MenuPartyMemberCmdSelectState.
constexpr uint32_t kCommandsLast = 0x002B99E4u;
constexpr uint32_t kFromChoiceToList = 0x002B7018u;   // 0x5B going to 0x5E.
constexpr uint32_t kFromChoiceBack = 0x002B6F30u;     // 0x5B going to 0x5C.
constexpr uint32_t kFromChoiceShowAll = 0x002B6B94u;  // 0x5B showing the popup.
constexpr uint32_t kFromChoiceAbilities = 0x002B6E0Cu; // 0x5B showing a weapon's abilities: the popup's, not the list's.
constexpr uint32_t kFromMoveRefused = 0x002B1028u;    // MenuItemMoveState, nowhere to put it.
constexpr uint32_t kFromPopupClosed = 0x002A67A8u;    // The item menu's message closing.

// Menu states.
constexpr uint32_t kStateCommandsOpen = 0x4Eu;
constexpr uint32_t kStateCommands = 0x4Fu;
constexpr uint32_t kStateMemberClose = 0x4Cu;
constexpr uint32_t kStateCommandsClose = 0x50u;
constexpr uint32_t kStateSwap = 0x51u;
constexpr uint32_t kStateEquipOpen = 0x57u;
constexpr uint32_t kStateAbilities = 0x6Au;
constexpr uint32_t kStateSlots = 0x58u;
constexpr uint32_t kStateSlotsClose = 0x59u;
constexpr uint32_t kStateChoiceOpen = 0x5Au;
constexpr uint32_t kStateChoice = 0x5Bu;
constexpr uint32_t kStateChoiceClose = 0x5Cu;
constexpr uint32_t kStateToList = 0x5Eu;
constexpr uint32_t kStateListOpen = 0x5Fu;
constexpr uint32_t kStateHoldingItem = 0xEu;
constexpr uint32_t kStateItemPopup = 0x3Fu;
constexpr uint32_t kStateItemGrid = 0x9u;
constexpr uint32_t kStateNotice = 0x4Du;

// Game data.
constexpr uint32_t kMenuStates = 0x0048235Cu;
constexpr uint32_t kMenuLayout = 0x00482360u;
constexpr uint32_t kMenuGrids = 0x00482364u;
constexpr uint32_t kMenu = 0x00482370u;
constexpr uint32_t kNoticeReturnState = 0x00482554u;
constexpr uint32_t kNoticeSound = 0x00482558u;
constexpr uint32_t kNoticeMode = 0x0048255Cu;
constexpr uint32_t kSlotWidgets = 0x0047ECE8u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataState = 0x10u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPool = 0x168u;
constexpr uint32_t kStackPlace = 0x6u;
constexpr uint32_t kStackFlags = 0xAu;
constexpr uint8_t kStackAside = 0x2u;
constexpr uint32_t kStackItem = 0x10u;
constexpr uint32_t kStackCount = 0x14u;
constexpr int16_t kStackMost = 99;
// ItemStackGetMaxCount: a0 a stack, the most it may hold (ItemDefGetStackLimit, held to
// 99 by the stack_limit_99 option): 20, 30 or 50 for some kinds in the bag.
constexpr uint32_t kStackGetMaxCount = 0x003D5C90u;
// The ranges of places, in the game's table (the seventh page moves them).
constexpr uint32_t kBagFirst = 0x00465A08u;
constexpr uint32_t kBagLast = 0x00465A10u;
constexpr uint32_t kStorageFirst = 0x00465A38u;
constexpr uint32_t kStorageLast = 0x00465A40u;
constexpr uint32_t kOverflowFirst = 0x00465B30u;
constexpr uint32_t kOverflowLast = 0x00465B38u;
constexpr int32_t kBagPageSlots = 40;
// The Items screen: its grid's data, what it's in the middle of, its icons.
constexpr uint32_t kMenuItemGrid = 0x00482374u;
constexpr uint32_t kGridTab = 0x11u;
constexpr uint32_t kGridMode = 0x14u;
constexpr uint32_t kModeBag = 0u;
constexpr uint32_t kModeOverflow = 9u;
constexpr uint32_t kItemCombining = 0x004823CCu;
constexpr uint32_t kItemBaiting = 0x00482488u;
constexpr uint16_t kItemIcons = 0x76u;
constexpr int kCellHeight = 50;
constexpr uint32_t kSoundSelect = 0xBu;
constexpr uint32_t kItemNoticeBytes = 64u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeMainMenu = 17u;
constexpr uint32_t kPad = 0x004B2570u;
constexpr uint32_t kPadButtons = 0x4u;
constexpr uint32_t kPadPrevious = 0x5Cu;
constexpr uint32_t kPadLock = 0x24Cu;
constexpr uint32_t kSquare = 0x80u;
constexpr uint32_t kR2 = 0x2u;
constexpr uint32_t kTriangle = 0x10u;
constexpr uint32_t kCross = 0x40u;
constexpr uint32_t kCircle = 0x20u;
constexpr uint32_t kL1 = 0x4u;
constexpr uint32_t kR1 = 0x8u;

constexpr uint16_t kChoiceTag = 0x14u;
constexpr uint16_t kChoiceWidget = 0x12Fu;
constexpr uint16_t kChoiceWidgets[] = {0x12Fu, 0x130u, 0x131u, 0x183u, 0x118u};
constexpr uint16_t kChoiceCursor = 0x183u;
constexpr uint16_t kItemGridTag = 3u;
constexpr uint16_t kMemberTag = 0x10u;
constexpr uint16_t kCommandTag = 0x11u;
// The commands' window, by the row of characters, and what is in it.
constexpr uint16_t kCommandWidgets[] = {0x11Au, 0x119u, 0x11Bu, 0x11Cu, 0x11Du, 0x11Eu, 0x183u, 0x118u};
// The commands' rows, for the active characters and the reserve (which can't
// switch: -1).
enum class Command
{
    Swap,
    Switch,
    Equipment,
    Abilities,
};
constexpr int16_t kCommandRowActive[] = {0, 1, 2, 3};
constexpr int16_t kCommandRowReserve[] = {0, -1, 1, 2};
constexpr uint32_t kGridCurrent = 0xCu;
constexpr uint32_t kGridMoved = 0x1Cu;
constexpr uint16_t kNoticeWidget = 0x21Eu;
constexpr uint32_t kFlagFirstSlotLocked = 0xB6u;
constexpr uint32_t kCandidateCount = 0xFCu;
constexpr uint32_t kCandidates = 0x100u;
constexpr uint16_t kHintWidget = 0x38u;
constexpr float kHintY = 18.0f;
constexpr float kHintHiddenY = -40.0f;
constexpr uint32_t kWidgetParent = 0x2u;
constexpr uint32_t kWidgetX = 0x14u;
constexpr uint32_t kWidgetY = 0x18u;
constexpr uint32_t kWidgetFlags = 0x1Cu;
constexpr uint32_t kWidgetTexts = 0x28u;
constexpr uint32_t kTextString = 0x4u;
constexpr uint32_t kWidgetSprites = 0x20u;
constexpr uint32_t kWidgetTargetX = 0x60u;
constexpr uint32_t kWidgetTargetY = 0x64u;
constexpr uint32_t kWidgetAlpha = 0x3Cu;
constexpr uint32_t kWidgetAlphaTarget = 0x4Cu;
constexpr uint32_t kCharaId = 0xCu;
constexpr uint32_t kCharaLevel = 0x10u;
constexpr int kBestSlots = 3;
constexpr uint32_t kGetEquipped[kBestSlots] = {0x388u, 0x38Cu, 0x3C4u};
constexpr uint32_t kSetEquipped[kBestSlots] = {0x398u, 0x39Cu, 0x3C8u};

constexpr float kFastRate = 2.0f;
// UiMoveWidgetUniform's call that moves the Items page's blue panel (widget 0x27) as
// the page opens.
constexpr uint32_t kFromItemsPanelSlide = 0x00296188u;
constexpr const char *kTextChanged = "Equipped the strongest gear.";
constexpr const char *kTextSame = "Already using the strongest gear.";
struct HintCell
{
    int16_t x;
    int16_t y;
    const char *text;
};
constexpr int16_t kHintLine = 22;
constexpr int16_t kHintColumn = 140;
constexpr int16_t kItemHintGap = 58;
constexpr int16_t kSidesX = 14;
constexpr int16_t kSideBelowY = 114;
constexpr int16_t kStorageButtonX = -26;
constexpr int16_t kStorageRowY = 160;
constexpr int16_t kStorageRow = 24;
constexpr HintCell kHintCells[] = {
    // The slots.
    {0, 0, "(#): Equip strongest"},
    {0, kHintLine, "[l1][r1]: Switch ally"},
    // The characters.
    {0, 0, "(X): Equipment"},
    {kHintColumn, 0, "(#): Abilities"},
    {0, kHintLine, "(A): Swap Allies"},
    {kHintColumn, kHintLine, "[r2]: Switch Chars"},
    // Items.
    // Each button over its word, in the free space left of the grid (the description
    // box would hide them: it is drawn after this widget).
    {0, 0, "(#)"},
    {0, kHintLine, "Select"},
    {0, kItemHintGap, "[l2]"},
    {0, kItemHintGap + kHintLine, "Sort"},
    {0, 2 * kItemHintGap, "[r2]"},
    {0, 2 * kItemHintGap + kHintLine, "Show"},
    {0, 2 * kItemHintGap + kHintLine + 18, "Equipment"}, // the filter's word is written here
    // With the red overflow page up.
    {0, 0, "(#)"},
    {0, kHintLine, "Select"},
    {0, kItemHintGap, "[r2]"},
    {0, kItemHintGap + kHintLine, "All in"},
    {0, kItemHintGap + 2 * kHintLine, "Storage"},
    // With items marked.
    {0, 0, "(X)"},
    {0, kHintLine, "Place"},
    {0, kItemHintGap, "(O)"},
    {0, kItemHintGap + kHintLine, "Clear"},
    {0, 2 * kItemHintGap, "[r2]"},
    {0, 2 * kItemHintGap + kHintLine, "Storage"},
    // Marked, with the red overflow page up.
    {0, 0, "(O)"},
    {0, kHintLine, "Clear"},
    {0, kItemHintGap, "[r2]"},
    {0, kItemHintGap + kHintLine, "Storage"},
    // Strategy: the allies, the commands, the abilities.
    {0, 0, "(X): Choose ally"},
    {kHintColumn, 0, "(O): Back"},
    {0, 0, "(X): Change"},
    {kHintColumn, 0, "(O): Back"},
    {0, 0, "(X): Suggest On/Off"},
    {kHintColumn, 0, "(A): Description"},
    {0, kHintLine, "(O): Back"},
    // Item Storage: L2 and R2 over and under the two sides' tabs, in place of the game's
    // pictures of them, so they look as every other hint; then each button beside its word,
    // under the tabs. Nothing marked:
    {kSidesX, 0, "[l2]"},
    {kSidesX, kSideBelowY, "[r2]"},
    {kStorageButtonX, kStorageRowY, "(#)"},
    {0, kStorageRowY, "Select"},
    {kStorageButtonX, kStorageRowY + kStorageRow, "[sel]"},
    {0, kStorageRowY + kStorageRow, "Sort"},
    {kStorageButtonX, kStorageRowY + 2 * kStorageRow, "[r3]"},
    {0, kStorageRowY + 2 * kStorageRow, "Equipment"}, // the filter's word is written here
    // Marked, the bag on show.
    {kSidesX, 0, "[l2]"},
    {kSidesX, kSideBelowY, "[r2]"},
    {kStorageButtonX, kStorageRowY, "(X)"},
    {0, kStorageRowY, "Place"},
    {kStorageButtonX, kStorageRowY + kStorageRow, "(A)"},
    {0, kStorageRowY + kStorageRow, "Store"},
    {kStorageButtonX, kStorageRowY + 2 * kStorageRow, "(O)"},
    {0, kStorageRowY + 2 * kStorageRow, "Clear"},
    // Marked, the storage on show.
    {kSidesX, 0, "[l2]"},
    {kSidesX, kSideBelowY, "[r2]"},
    {kStorageButtonX, kStorageRowY, "(X)"},
    {0, kStorageRowY, "Place"},
    {kStorageButtonX, kStorageRowY + kStorageRow, "(A)"},
    {0, kStorageRowY + kStorageRow, "Take"},
    {kStorageButtonX, kStorageRowY + 2 * kStorageRow, "(O)"},
    {0, kStorageRowY + 2 * kStorageRow, "Clear"},
};
constexpr int kHintCellCount = static_cast<int>(std::size(kHintCells));
constexpr int kSlotsFirst = 0;
constexpr int kSlotsCount = 2;
constexpr int kAlliesFirst = 2;
constexpr int kAlliesCount = 4;
constexpr int kItemsFirst = 6;
constexpr int kItemsCount = 7;
constexpr int kFilterCell = 12;
constexpr int kItemsOverflowFirst = 13;
constexpr int kItemsOverflowCount = 5;
constexpr int kItemsMarkedFirst = 18;
constexpr int kItemsMarkedCount = 6;
constexpr int kItemsMarkedOverflowFirst = 24;
constexpr int kTacticsMemberFirst = 28;
constexpr int kTacticsMemberCount = 2;
constexpr int kTacticsCommandFirst = 30;
constexpr int kTacticsCommandCount = 2;
constexpr int kTacticsAbilityFirst = 32;
constexpr int kTacticsAbilityCount = 3;
constexpr int kItemsMarkedOverflowCount = 4;
constexpr int kStorageHints = 35;
constexpr int kStorageFilterCell = 42;
constexpr int kStorageMarkedBag = 43;
constexpr int kStorageMarkedStorage = 51;
constexpr int kStorageHintCount = 8;
constexpr int kStorageSideCount = 2;
constexpr int kMostItemHints = 8;
static_assert(kHintCellCount == kStorageMarkedStorage + kStorageHintCount);
// The hints stand in the free space left of the grid, on the screen, as extra lines
// of the selected item's name: the Items screen draws that, and not the hint widget.
constexpr uint16_t kItemNameWidget = 0x1AAu;
// Item Storage: the states of the transporter's menu (normal.bin's table: 0x20 the grid,
// 0x25 a message, 0x37 an item in hand), its widgets, and what draws its page again.
constexpr uint32_t kStorageGridState = 0x0037FB00u;
constexpr uint32_t kStorageStates = 0x0048470Cu;
constexpr uint32_t kStorageStateNotice = 0x25u;
constexpr uint32_t kStorageStateInHand = 0x37u;
constexpr uint16_t kStorageNoticeWidget = 0x764Eu;
constexpr uint32_t kShowItemCounts = 0x002A32D0u; // a0 the grid, a1 and a2 its widgets
constexpr uint32_t kModeStorage = 1u;
constexpr uint32_t kR3 = 0x400u;
constexpr int kItemHintX = 54;
constexpr int kItemHintY = 100;
constexpr int kItemNameLines = 4;
// "New" on what has come since the screen last showed: on the cell's top left. The first
// cell's middle is at (147, 121) on the screen, and the cells 42 by 50.
constexpr int kNewFirstX = 128;
constexpr int kNewFirstY = 98;
constexpr int kNewCellWidth = 42;
constexpr int kNewCellHeight = 50;
constexpr uint32_t kNewColour = 0xFF30D0F0u;
constexpr uint32_t kStackData = 0x10u;
constexpr uint32_t kSaveSetLastSlot = 0x00376210u;
constexpr uint32_t kSelect = 0x100u;
constexpr uint32_t kL2 = 0x1u;
// The filter: what shows, by the kind of the item (its record's +2). A sprite has no colour
// of its own, so the rest go as an empty cell's do (MenuItemGridCellSetEmpty): no size. Their
// counts, the digits of widget 0x67, go by where they stand.
constexpr const char *kFilterNames[] = {"All", "Gear", "Usable", "Parts", "Other"};
constexpr int kFilterCount = 5;
constexpr uint16_t kItemCounts = 0x77u;
constexpr uint16_t kItemMarks = 0x74u;
constexpr uint32_t kWidgetSubItems = 0x24u;
constexpr uint32_t kDefKind = 0x2u;
[[maybe_unused]] constexpr uint32_t kDefName = 0xCu;
constexpr uint32_t kDefSellPrice = 0x1Cu;
// The price, in the free column under the hints; which plans use it, on the name's line.
constexpr int kPriceY = 290;
// The page's category, in the free space over the first hint.
constexpr int kPageY = kItemHintY - 28;
constexpr int kPlansX = 264;
constexpr int kPlansY = 358;
constexpr uint32_t kDetailBytes = 72u;
constexpr uint32_t kDetailColour = 0xFFB0D8F0u;
// The Factory's plans: the table (game data +8, +0xA4, +0xC) has its count at +0x7C and its
// plans at +0x8C, 0x18 apart. A plan: what it makes (+4), its materials (+8 how many, +0xC
// the rows, 0x10 apart: an item, how many, flags, the first whether the plan names it yet)
// and +0x14, whose first bit says the player has it. Only what the game would show counts.
constexpr uint32_t kGameDataWorld = 0x8u;
constexpr uint32_t kWorldFactory = 0xA4u;
constexpr uint32_t kFactoryPlans = 0xCu;
constexpr uint32_t kPlansCount = 0x7Cu;
constexpr uint32_t kPlansFirst = 0x8Cu;
constexpr uint32_t kPlanStride = 0x18u;
constexpr uint32_t kPlanProduct = 0x4u;
// The plan's own name on the product ("Hide from beasts"), which keeps a riddle a riddle.
constexpr uint32_t kProductPlanName = 0x10u;
constexpr uint32_t kBlueprintGridBuild = 0x004F9F50u;
constexpr const char *kPlanUseFile = "build/plan-use.txt";
constexpr uint32_t kPlanRowCount = 0x8u;
constexpr uint32_t kPlanRows = 0xCu;
constexpr uint32_t kPlanFlags = 0x14u;
constexpr uint32_t kPlanRowStride = 0x10u;
// Item Storage's plan box, in the bounty hint's style (bounty_hints.cpp): a copy of the box
// with the item's name (its frame's pieces stretched to the text), drawn just before the hand.
constexpr uint16_t kStorageItemBox = 0x762Du;
constexpr uint16_t kStorageHand = 0x7632u;
constexpr uint16_t kPlanBoxId = 0x7FE2u;
constexpr uint32_t kNodeBack = 4u, kNodeNext = 8u, kNodeBytes = 0xCu;
constexpr uint32_t kWidgetBytes = 0x94u, kWidgetParentLink = 0x84u, kWidgetLinks = 0x88u;
constexpr uint32_t kPlanBoxSprites = 24u;
constexpr uint32_t kPlanBoxBytes = kNodeBytes + 4u + kWidgetBytes + 0xCu + (kPlanBoxSprites + 1u) * 0x20u + 2u * 0x10u + 4u;
constexpr uint32_t kPlanBoxColour = 0xFF303030u; // the item box's own letters, as the bounty hint's
constexpr int kPlanBoxTextX = 18;
// The game's measure of a text in its letters (bounty_hints.cpp widthOf).
constexpr uint32_t kStyleInit = 0x002931C0u, kMeasure = 0x0026DAF0u, kStyle = 0x004DB150u, kFont = 2u;
constexpr uint32_t kScratchBytes = 0x110u;
constexpr uint32_t kPlanRowFlags = 0x8u;
constexpr int kMostPlanRows = 8;
// Strategy's three states.
constexpr uint32_t kTacticsMemberState = 0x003552F0u;
constexpr uint32_t kTacticsCommandState = 0x003546E0u;
constexpr uint32_t kTacticsAbilityState = 0x00353E30u;
constexpr uint32_t kTextBytes = 0x10u;
constexpr uint32_t kTextStyle = 0x00020000u; // as the name's own line
constexpr uint32_t kTextColour = 0xFF303030u;
constexpr uint32_t kSpriteBytes = 0x20u;
constexpr float kHintXSlots = 332.0f;
// Well inside the screen: a line reaching its right edge costs the scene its depth buffer.
constexpr float kHintXAllies = 201.0f;
constexpr const char *kTextRefused = "This item can't go there.\nYou may already be carrying\nthe most you can of it.";

enum class Answer
{
    None,
    Change,
    Back,
};

enum class Step
{
    Idle,
    Index,
    Chara,
    Flag,
    Fill,
    Current,
    Equip,
    Icon,
    Visible,
    Stats,
    Layout,
    Sound,
    Text,
    Done,
    Switched,
};

PS2Runtime::RecompiledFunction g_setState = nullptr;
PS2Runtime::RecompiledFunction g_choiceDim = nullptr;
PS2Runtime::RecompiledFunction g_gridInput = nullptr;
PS2Runtime::RecompiledFunction g_setAlpha = nullptr;
PS2Runtime::RecompiledFunction g_fadeAlpha = nullptr;
PS2Runtime::RecompiledFunction g_fadeColor = nullptr;
PS2Runtime::RecompiledFunction g_moveWidget = nullptr;
PS2Runtime::RecompiledFunction g_fill = nullptr;
PS2Runtime::RecompiledFunction g_equippable = nullptr;
PS2Runtime::RecompiledFunction g_slotSelect = nullptr;
PS2Runtime::RecompiledFunction g_visibleById = nullptr;
PS2Runtime::RecompiledFunction g_visible = nullptr;
PS2Runtime::RecompiledFunction g_fadeSequence = nullptr;
PS2Runtime::RecompiledFunction g_itemGrid = nullptr;
PS2Runtime::RecompiledFunction g_storageGrid = nullptr;

std::atomic<bool> g_quick{true};
std::atomic<bool> g_fast{true};
int g_plainSpeed = 0; // PlainSpeed's, on the game's thread
std::atomic<bool> g_quickItems{true};
std::atomic<bool> g_hintsShown{true};

// The popup, run unseen.
bool g_noChoice = false;
Answer g_answer = Answer::None;
bool g_hideChoice = false;
bool g_restoreChoice = false;
bool g_moveRefused = false;
// Allies: Cross goes straight to Equipment, through the commands, unseen.
Command g_command = Command::Equipment;
float g_hintX = kHintXSlots;
float g_hintY = kHintY;
// Items: what's marked, the moves under way, and our calls in between.
enum class ItemStep
{
    Idle,
    Sounded,
    Moved,
    Refreshed,
    Noticed,
};
ItemStep g_itemStep = ItemStep::Idle;
// The two screens with the bag's grid: the main menu's Items, and the transporter's Item
// Storage, which shows the bag or the storage with widgets and lists of its own.
struct ItemScreen
{
    uint32_t layout, grids, grid; // where the game keeps each
    uint32_t gridState;
    uint16_t gridTag, name, icons, marks, counts;
    int pageY;
    bool storage;
};
constexpr ItemScreen kItemsScreen{kMenuLayout, kMenuGrids, kMenuItemGrid, kStateItemGrid, kItemGridTag,
                                  kItemNameWidget, kItemIcons, kItemMarks, kItemCounts, kPageY, false};
constexpr ItemScreen kStorageScreen{0x00484710u, 0x00484720u, 0x00484740u, 0x20u, 0xBu,
                                    0x762Eu, 0x7602u, 0x7600u, 0x7603u, 64, true};
const ItemScreen *g_screen = &kItemsScreen;
// Item Storage's message: the window's own text, put back as it closes.
bool g_storageNotice = false;
bool g_storageNoticeNext = false;
uint32_t g_storageNoticeText = 0u;
std::vector<uint32_t> g_marks;
std::vector<uint32_t> g_job;
size_t g_jobIndex = 0u;
int g_jobMoved = 0;
int g_jobFailed = 0;
int32_t g_jobFrom = 0;
bool g_jobToStorage = false;
bool g_itemHint = false;
int g_bobFrame = 0;
uint32_t g_itemNotice = 0u;
uint32_t g_newWord = 0u;
int g_filter = 0;
uint32_t g_detailText = 0u;
// The page's category, over the hints: the kind its first item is, and a + when the page runs
// on into another (the Arrange by category of items_menu.cpp puts each kind together).
uint32_t g_pageText = 0u;
uint32_t g_priceText = 0u;
PS2Runtime::RecompiledFunction g_blueprintGridBuild = nullptr;
// An item's id to the plans the player has that name it. The table is in memory only while
// the Factory is open, so this is taken there and kept in a file.
std::map<int, std::vector<std::string>> g_planUse;
uint32_t g_detailDef = 0u;
// Whether the plan list was read from the Factory's table since Items or Item Storage came up.
bool g_planUseFresh = false;
// The plans came from the disc (takeDiscPlans): the kept list is not needed.
bool g_discPlansRead = false;
// Item Storage's plan box: its memory (node, widget, pieces, text), a scratch for measuring,
// a string for each text (the game keeps a string's laid-out letters by its address), and
// whether it showed this frame (then the plan line on the item's name is left out).
uint32_t g_planBox = 0u;
uint32_t g_planScratch = 0u;
std::map<std::string, uint32_t> g_planBoxStrings;
bool g_planBoxShown = false;
PS2Runtime::RecompiledFunction g_tacticsMember = nullptr;
PS2Runtime::RecompiledFunction g_tacticsCommand = nullptr;
PS2Runtime::RecompiledFunction g_tacticsAbility = nullptr;
bool g_tacticsHint = false;
// What the Items screen has shown, by stack and its item, since this save was loaded.
std::set<uint64_t> g_seenStacks;
bool g_seenValid = false;
std::set<uint64_t> g_newStacks;
PS2Runtime::RecompiledFunction g_saveSetLastSlot = nullptr;
// The name's list with the hints added, and its own, while they show.
uint32_t g_itemHintList = 0u;
// The buttons' own list, on the icons, which are up whatever the cursor is on: the name is
// hidden over an empty cell, just where marked items are often put.
uint32_t g_itemButtonList = 0u;
uint32_t g_itemNameTexts = 0u;
uint32_t g_itemNameWidget = 0u;
uint32_t g_savedItemRa = 0u;
uint32_t g_savedItemState = 0u;
uint32_t g_savedItemEntry = 0u;
bool g_directEquip = false;
bool g_directAnswered = false;
bool g_cursorHidden = false;
bool g_memberHint = false;
uint32_t g_hintStrings[kHintCellCount] = {};
uint32_t g_hintList = 0u;
uint32_t g_noSprites = 0u;
uint32_t g_savedTexts = 0u;
uint32_t g_savedSprites = 0u;
uint16_t g_hintParent = 0u;
int g_hintFirst = 0;
int g_hintCount = 0;
uint32_t g_savedState = 0u;
uint32_t g_textRefused = 0u;

// The list.
uint32_t g_chara = 0u;

// Square's calls, one after the other.
Step g_step = Step::Idle;
uint32_t g_savedRa = 0u;
uint32_t g_index = 0u;
uint32_t g_bestItem = 0u;
int g_slot = 0;
bool g_firstLocked = false;
bool g_changed = false;
uint32_t g_textChanged = 0u;
uint32_t g_textSame = 0u;

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

template <typename T>
void write(uint8_t *rdram, uint32_t address, T value)
{
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(T) <= PS2_RAM_SIZE)
    {
        std::memcpy(rdram + address, &value, sizeof(T));
    }
}

uint32_t readU32(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    read(rdram, address, value);
    return value;
}

void setReg(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, value);
}

bool inMainMenu(const uint8_t *rdram)
{
    return readU32(rdram, kGameMode) == kModeMainMenu;
}

uint32_t findWidgetIn(const uint8_t *rdram, uint32_t layout, uint16_t id)
{
    uint32_t node = readU32(rdram, readU32(rdram, layout));
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = readU32(rdram, node);
        uint16_t widgetId = 0u;
        if (widget == 0u || !read(rdram, widget, widgetId))
        {
            return 0u;
        }
        if (widgetId == id)
        {
            return widget;
        }
        node = readU32(rdram, node + 8u);
    }
    return 0u;
}

uint32_t findWidget(const uint8_t *rdram, uint16_t id)
{
    return findWidgetIn(rdram, kMenuLayout, id);
}

// On the screen with the bag's grid that is up.
uint32_t findItemWidget(const uint8_t *rdram, uint16_t id)
{
    return findWidgetIn(rdram, g_screen->layout, id);
}

// As UiEntryListFindByTag: entries of 0x20 bytes, each starting with a pointer to
// something whose first halfword is the tag.
uint32_t findEntryIn(const uint8_t *rdram, uint32_t grids, uint16_t tag)
{
    uint32_t entry = readU32(rdram, readU32(rdram, grids) + 4u);
    for (int guard = 0; entry != 0u && guard < 256; ++guard, entry += 0x20u)
    {
        const uint32_t pointer = readU32(rdram, entry);
        if (pointer == 0u)
        {
            return 0u;
        }
        uint16_t entryTag = 0u;
        if (read(rdram, pointer, entryTag) && entryTag == tag)
        {
            return entry;
        }
    }
    return 0u;
}

uint32_t findEntry(const uint8_t *rdram, uint16_t tag)
{
    return findEntryIn(rdram, kMenuGrids, tag);
}

// How strong an item is, as the screens compare it: a weapon's power (its data's
// +6, ten bits), clothing's defence (its data's +0x14). Nothing to say of the rest.
int strength(const uint8_t *rdram, uint32_t item)
{
    const uint32_t def = readU32(rdram, item + 0x10u);
    int8_t kind = -1;
    if (def == 0u || !read(rdram, def + 2u, kind))
    {
        return 0;
    }
    const uint32_t data = readU32(rdram, def + 0x20u);
    if (data == 0u)
    {
        return 0;
    }
    if (kind == 0 || kind == 1)
    {
        uint16_t power = 0u;
        read(rdram, data + 6u, power);
        return power & 0x3FFu;
    }
    if (kind == 2)
    {
        int16_t defense = 0;
        read(rdram, data + 0x14u, defense);
        return defense;
    }
    return 0;
}

// A weapon needs a level (its data's +4, seven bits); nothing else does.
bool levelTooLow(const uint8_t *rdram, uint32_t item, uint32_t chara)
{
    const uint32_t def = readU32(rdram, item + 0x10u);
    int8_t kind = -1;
    if (def == 0u || !read(rdram, def + 2u, kind) || (kind != 0 && kind != 1))
    {
        return false;
    }
    uint8_t needed = 0u;
    uint16_t level = 0u;
    return read(rdram, readU32(rdram, def + 0x20u) + 4u, needed) && read(rdram, chara + kCharaLevel, level) &&
           level < (needed & 0x7Fu);
}

void sortCandidates(uint8_t *rdram)
{
    const uint32_t menu = readU32(rdram, kMenu);
    int16_t count = 0;
    if (menu == 0u || g_chara == 0u || !read(rdram, menu + kCandidateCount, count) || count < 2)
    {
        return;
    }
    struct Row
    {
        uint32_t item;
        bool tooLow;
        int strength;
    };
    std::vector<Row> rows;
    rows.reserve(static_cast<size_t>(count));
    for (int16_t index = 0; index < count; ++index)
    {
        const uint32_t item = readU32(rdram, menu + kCandidates + static_cast<uint32_t>(index) * 4u);
        if (item == 0u)
        {
            return;
        }
        rows.push_back({item, levelTooLow(rdram, item, g_chara), strength(rdram, item)});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.tooLow != b.tooLow)
        {
            return b.tooLow;
        }
        return a.strength > b.strength;
    });
    for (int16_t index = 0; index < count; ++index)
    {
        write(rdram, menu + kCandidates + static_cast<uint32_t>(index) * 4u, rows[static_cast<size_t>(index)].item);
    }
}

void setHint(uint8_t *rdram, bool show);
void hideItemHints(uint8_t *rdram);
void hidePlanBox(uint8_t *rdram);
void placePlanBox(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);
void showStorageSides(uint8_t *rdram);
bool shownPlaces(const uint8_t *rdram, int32_t &first, int32_t &last, bool &overflow);
int16_t stackPlace(const uint8_t *rdram, uint32_t stack);
template <typename Visit>
void eachStack(const uint8_t *rdram, Visit visit);
uint64_t stackKey(const uint8_t *rdram, uint32_t stack);
void applyFilter(uint8_t *rdram);
void writeDetail(uint8_t *rdram);
void writePage(uint8_t *rdram);
uint32_t findEntry(const uint8_t *rdram, uint16_t tag);
void stripButtons(uint8_t *rdram, uint32_t mask);
void hideHeldButtons(uint8_t *rdram);
void clearItemMarks(uint8_t *rdram);

bool pressed(const uint8_t *rdram, uint32_t mask)
{
    const uint32_t buttons = readU32(rdram, kPad + kPadButtons);
    const uint32_t previous = readU32(rdram, kPad + kPadPrevious);
    return readU32(rdram, kPad + kPadLock) == 0u && (buttons & ~previous & mask) != 0u;
}

bool squarePressed(const uint8_t *rdram)
{
    return pressed(rdram, kSquare);
}

void setWidgetHidden(uint8_t *rdram, uint32_t widget, bool hidden)
{
    uint16_t flags = 0u;
    read(rdram, widget + kWidgetFlags, flags);
    write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(hidden ? flags | 1u : flags & ~1u));
}

// Which of the commands' widgets the game itself had hidden, for showing them again as
// they were: some are never shown on this list.
bool g_commandsSaved = false;
bool g_commandsWereHidden[std::size(kCommandWidgets)] = {};

void setCommandsHidden(uint8_t *rdram, bool hidden)
{
    size_t index = 0u;
    for (const uint16_t id : kCommandWidgets)
    {
        const uint32_t widget = findWidget(rdram, id);
        if (widget != 0u)
        {
            uint16_t flags = 0u;
            read(rdram, widget + kWidgetFlags, flags);
            if (hidden && !g_commandsSaved)
            {
                g_commandsWereHidden[index] = (flags & 1u) != 0u;
            }
            setWidgetHidden(rdram, widget, hidden || (g_commandsSaved && g_commandsWereHidden[index]));
        }
        ++index;
    }
    g_commandsSaved = hidden;
}

// Other screens use the cursor, and show it by its alpha alone.
void showCursorUnlit(uint8_t *rdram)
{
    g_cursorHidden = false;
    const uint32_t cursor = findWidget(rdram, kChoiceCursor);
    if (cursor != 0u)
    {
        setWidgetHidden(rdram, cursor, false);
        write<float>(rdram, cursor + kWidgetAlpha, 0.0f);
        write<float>(rdram, cursor + kWidgetAlphaTarget, 0.0f);
    }
}

void setPopupHidden(uint8_t *rdram, bool hidden)
{
    for (const uint16_t id : kChoiceWidgets)
    {
        const uint32_t widget = findWidget(rdram, id);
        if (widget != 0u)
        {
            setWidgetHidden(rdram, widget, hidden);
        }
    }
}

// a0 the state machine, a1 the state.
void setState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t state = getRegU32(ctx, 5);
    if (g_tacticsHint)
    {
        g_tacticsHint = false;
        setHint(rdram, false);
    }
    if (g_itemHint && state != g_screen->gridState)
    {
        g_itemHint = false;
        const int filterWas = g_filter;
        g_filter = 0;
        applyFilter(rdram);
        g_filter = filterWas;
        g_detailDef = 0xFFFFFFFFu;
        g_planUseFresh = false;
        hideItemHints(rdram);
        if (g_screen->storage)
        {
            showStorageSides(rdram);
        }
        clearItemMarks(rdram);
    }
    // Item Storage's message closes to the game's "item in hand" state: there is none, so back
    // to the grid.
    if (g_storageNotice && state != kStorageStateNotice)
    {
        g_storageNotice = false;
        const uint32_t notice = findWidgetIn(rdram, kStorageScreen.layout, kStorageNoticeWidget);
        const uint32_t texts = notice != 0u ? readU32(rdram, notice + kWidgetTexts) : 0u;
        if (texts != 0u)
        {
            write<uint32_t>(rdram, texts + kTextString, g_storageNoticeText);
        }
        if (state == kStorageStateInHand)
        {
            setReg(ctx, 5, kStorageScreen.gridState);
        }
    }
    if ((ra == kFromSlotToChoice && state == kStateChoiceOpen) || (ra == kFromSlotBack && state == kStateSlotsClose))
    {
        g_noChoice = false;
        if (g_quick.load(std::memory_order_relaxed))
        {
            setHint(rdram, false);
        }
        if (g_cursorHidden && state == kStateSlotsClose)
        {
            showCursorUnlit(rdram);
        }
    }
    if ((ra == kFromMemberChosen && state == kStateCommandsOpen) ||
        (ra == kFromMemberBack && state == kStateMemberClose))
    {
        if (g_memberHint)
        {
            setHint(rdram, false);
            g_memberHint = false;
        }
        if (state == kStateCommandsOpen)
        {
            g_directEquip = g_quick.load(std::memory_order_relaxed);
            g_directAnswered = false;
        }
    }
    if (g_directEquip && ra == kFromCommandsOpen && state == kStateCommands)
    {
        setCommandsHidden(rdram, true);
        g_cursorHidden = true;
    }
    if (g_directEquip && ra >= kCommandsFirst && ra <= kCommandsLast && state != kStateCommandsClose)
    {
        // The highlight comes back as the commands start.
        setCommandsHidden(rdram, true);
        if (state != kStateEquipOpen)
        {
            // The other screens use the cursor; the slots would show it.
            showCursorUnlit(rdram);
        }
        if (state != kStateEquipOpen && state != kStateAbilities && state != kStateSwap)
        {
            g_directEquip = false;
        }
    }
    else if (g_quick.load(std::memory_order_relaxed) && g_noChoice && state == kStateChoice)
    {
        if (ra == kFromChoiceOpen)
        {
            g_answer = Answer::Change;
            setPopupHidden(rdram, true);
            // The popup's cursor stays where it was last left.
            const uint32_t entry = findEntry(rdram, kChoiceTag);
            if (entry != 0u)
            {
                write<int16_t>(rdram, entry + 0x14u, 0);
                write<int16_t>(rdram, entry + 0x16u, 0);
            }
        }
        else if (ra == kFromReturnToChoice)
        {
            g_answer = Answer::Back;
        }
    }
    if (g_hideChoice && ra == kFromChoiceToList && state == kStateToList)
    {
        // Past the popup's flash, to the list.
        setReg(ctx, 5, kStateListOpen);
        setPopupHidden(rdram, true);
        g_hideChoice = false;
    }
    else if (g_hideChoice && ra == kFromChoiceBack && state == kStateChoiceClose)
    {
        setPopupHidden(rdram, true);
        showCursorUnlit(rdram);
        g_hideChoice = false;
    }
    if (state == kStateToList || state == kStateChoiceClose)
    {
        g_restoreChoice = false;
    }
    if (g_quick.load(std::memory_order_relaxed) && ra == kFromMoveRefused && state == kStateHoldingItem &&
        g_textRefused != 0u)
    {
        // The game only plays a sound: say why, then carry on holding the item.
        const uint32_t notice = findWidget(rdram, kNoticeWidget);
        const uint32_t texts = notice != 0u ? readU32(rdram, notice + kWidgetTexts) : 0u;
        if (texts != 0u)
        {
            write<uint32_t>(rdram, texts + kTextString, g_textRefused);
            setReg(ctx, 5, kStateItemPopup);
            g_moveRefused = true;
        }
    }
    else if (g_moveRefused && ra == kFromPopupClosed && state == kStateItemGrid)
    {
        g_moveRefused = false;
        setReg(ctx, 5, kStateHoldingItem);
        const uint32_t grids = readU32(rdram, kMenuGrids);
        const uint32_t entry = findEntry(rdram, kItemGridTag);
        if (grids != 0u && entry != 0u)
        {
            write<uint32_t>(rdram, grids + kGridCurrent, entry);
            write<uint32_t>(rdram, grids + kGridMoved, 0u);
        }
    }
    g_setState(rdram, ctx, runtime);
}

// a1 the row dimmed.
void choiceDim(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t row = getRegU32(ctx, 5);
    if ((ra == kFromDimSlots || ra == kFromDimEmpty) && row == 1u)
    {
        g_noChoice = true;
    }
    else if (ra == kFromDimChange && row == 0u)
    {
        g_noChoice = false;
    }
    g_choiceDim(rdram, ctx, runtime);
}

// Returns 1 for Cross, 2 for Circle.
void gridInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    hideHeldButtons(rdram);
    const uint32_t from = getRegU32(ctx, 31);
    if (from == kFromMemberInput && g_quick.load(std::memory_order_relaxed))
    {
        {
            g_hintFirst = kAlliesFirst;
            g_hintCount = kAlliesCount;
            g_hintX = kHintXAllies;
            g_hintY = kHintY;
            setHint(rdram, true);
            g_memberHint = true;
        }
        const uint32_t member = findEntry(rdram, kMemberTag);
        int16_t row = 0;
        read(rdram, member + 0x16u, row);
        g_command = Command::Equipment;
        bool shortcut = false;
        uint32_t button = 0u;
        if (squarePressed(rdram))
        {
            g_command = Command::Abilities;
            shortcut = true;
            button = kSquare;
        }
        else if (pressed(rdram, kTriangle))
        {
            g_command = Command::Swap;
            shortcut = true;
            button = kTriangle;
        }
        else if (pressed(rdram, kR2) && row == 0)
        {
            g_command = Command::Switch;
            shortcut = true;
            button = kR2;
        }
        if (shortcut)
        {
            // As if Cross: the game's sound, its checks, and on to the commands. The
            // button itself goes: this screen's grid answers 6, not Cross's 1, while
            // Square, Triangle or a shoulder button is newly pressed.
            stripButtons(rdram, button);
            uint32_t buttons = readU32(rdram, kPad + kPadButtons);
            uint32_t previous = readU32(rdram, kPad + kPadPrevious);
            write<uint32_t>(rdram, kPad + kPadButtons, buttons | kCross);
            write<uint32_t>(rdram, kPad + kPadPrevious, previous & ~kCross);
        }
    }
    else if (from == kFromCommandsInput && g_directEquip)
    {
        if (g_directAnswered)
        {
            // Not taken (the game has this command dimmed): show the commands after all.
            g_directEquip = false;
            setCommandsHidden(rdram, false);
            g_cursorHidden = false;
        }
        else
        {
            g_directAnswered = true;
            const uint32_t member = findEntry(rdram, kMemberTag);
            const uint32_t commands = findEntry(rdram, kCommandTag);
            int16_t row = 0;
            read(rdram, member + 0x16u, row);
            if (commands != 0u)
            {
                write<int16_t>(rdram, commands + 0x14u, 0);
                const int index = static_cast<int>(g_command);
            write<int16_t>(rdram, commands + 0x16u, row == 0 ? kCommandRowActive[index] : kCommandRowReserve[index]);
            }
            setReturnS32(ctx, 1);
            ctx->pc = from;
            return;
        }
    }
    if (getRegU32(ctx, 31) == kFromChoiceInput)
    {
        if (g_answer != Answer::None)
        {
            const int32_t answer = g_answer == Answer::Change ? 1 : 2;
            g_answer = Answer::None;
            g_hideChoice = true;
            g_restoreChoice = true;
            setReturnS32(ctx, answer);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        if (g_restoreChoice)
        {
            // Our answer wasn't taken (the game's story lock): show the popup after all.
            g_restoreChoice = false;
            g_hideChoice = false;
            setPopupHidden(rdram, false);
            const uint32_t widget = findWidget(rdram, kChoiceWidget);
            if (widget != 0u)
            {
                write<float>(rdram, widget + kWidgetAlpha, 1.0f);
                write<float>(rdram, widget + kWidgetAlphaTarget, 1.0f);
            }
        }
    }
    g_gridInput(rdram, ctx, runtime);
}

// a1 the widget, f12 the alpha.
void setAlpha(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_hideChoice && getRegU32(ctx, 31) == kFromChoiceShow)
    {
        ctx->f[12] = 0.0f;
    }
    g_setAlpha(rdram, ctx, runtime);
}

// f13 the alpha's change per frame.
void fadeAlpha(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_plainSpeed == 0 && g_fast.load(std::memory_order_relaxed) && inMainMenu(rdram))
    {
        ctx->f[13] *= kFastRate;
    }
    g_fadeAlpha(rdram, ctx, runtime);
}

// f16 the colour's change per frame.
void fadeColor(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_plainSpeed == 0 && g_fast.load(std::memory_order_relaxed) && inMainMenu(rdram))
    {
        ctx->f[16] *= kFastRate;
    }
    g_fadeColor(rdram, ctx, runtime);
}

// f12 the share of the way covered each frame, for the usual kind of move (t0 0).
void moveWidget(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // Not the Items page's blue panel: faster, it showed past the left edge for a few
    // frames as the page opened (2026-12-18).
    if (g_plainSpeed == 0 && getRegU32(ctx, 31) != kFromItemsPanelSlide && g_fast.load(std::memory_order_relaxed) && getRegU32(ctx, 8) == 0u && inMainMenu(rdram) && ctx->f[12] > 0.0f &&
        ctx->f[12] <= 0.5f)
    {
        ctx->f[12] *= kFastRate;
    }
    g_moveWidget(rdram, ctx, runtime);
}

// While the popup runs unseen, it and its panels aren't shown at all.
void visibleById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (g_hideChoice && (ra == kFromChoiceShowAll || ra == kFromChoiceAbilities))
    {
        ctx->pc = ra;
        return;
    }
    g_visibleById(rdram, ctx, runtime);
}

void visible(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (g_directEquip && ra == kFromCommandsShow)
    {
        ctx->pc = ra;
        return;
    }
    g_visible(rdram, ctx, runtime);
}

// The flash on "Equipment" and the commands fading, which nobody has seen.
void fadeSequence(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    if (g_directEquip && (from == kFromSlotsFlash || from == kFromAbilitiesFlash || from == kFromSwapFlash))
    {
        g_directEquip = false;
        setReturnS32(ctx, 1);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_fadeSequence(rdram, ctx, runtime);
}

// a1 the character.
void equippable(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kFromFillCheck)
    {
        g_chara = getRegU32(ctx, 5);
    }
    g_equippable(rdram, ctx, runtime);
}

void afterFill(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    sortCandidates(rdram);
}

void fill(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // Square's calls sort for themselves.
    if (g_step != Step::Idle || !g_quick.load(std::memory_order_relaxed))
    {
        g_fill(rdram, ctx, runtime);
        return;
    }
    g_chara = 0u;
    rg::hooks::callThen(g_fill, rdram, ctx, runtime, &afterFill, 0u);
}

bool filterShows(int kind)
{
    switch (g_filter)
    {
    case 1:
        return kind >= 0 && kind <= 3;
    case 2:
        return (kind >= 4 && kind <= 7) || kind == 21;
    case 3:
        return kind == 10 || kind == 11;
    case 4:
        return !(kind >= 0 && kind <= 7) && kind != 21 && kind != 10 && kind != 11;
    default:
        return true;
    }
}

void applyFilter(uint8_t *rdram)
{
    const uint32_t widget = findItemWidget(rdram, g_screen->icons);
    const uint32_t sprites = widget != 0u ? readU32(rdram, widget + kWidgetSprites) : 0u;
    int32_t first = 0, last = -1;
    bool overflow = false;
    if (sprites == 0u || !shownPlaces(rdram, first, last, overflow))
    {
        return;
    }
    uint8_t kinds[kBagPageSlots];
    std::memset(kinds, 0xFF, sizeof(kinds));
    eachStack(rdram, [&](uint32_t stack) {
        const int32_t place = stackPlace(rdram, stack);
        if (place >= first && place <= last && place - first < kBagPageSlots)
        {
            uint8_t kind = 0u;
            read(rdram, readU32(rdram, stack + kStackData) + kDefKind, kind);
            kinds[place - first] = kind;
        }
    });
    // Each hidden cell keeps what it had, for showing it again: the icon (its size and its
    // texels' size) and the placed-trap mark over it (widget 0x74). Icons differ in size, so
    // nothing is written to a cell that isn't hidden.
    struct Kept
    {
        bool hidden = false;
        int16_t icon[4] = {};
        int16_t mark[4] = {};
    };
    static Kept kept[kBagPageSlots];
    static int32_t keptFirst = -1;
    if (keptFirst != first)
    {
        for (Kept &cell : kept)
        {
            cell = Kept{};
        }
        keptFirst = first;
    }
    const uint32_t markWidget = findItemWidget(rdram, g_screen->marks);
    const uint32_t marks = markWidget != 0u ? readU32(rdram, markWidget + kWidgetSprites) : 0u;
    const auto sizes = [&](uint32_t sprite, int16_t (&out)[4]) {
        read(rdram, sprite + 4u, out[0]);
        read(rdram, sprite + 6u, out[1]);
        read(rdram, sprite + 0xCu, out[2]);
        read(rdram, sprite + 0xEu, out[3]);
    };
    const auto setSizes = [&](uint32_t sprite, const int16_t (&in)[4]) {
        write<int16_t>(rdram, sprite + 4u, in[0]);
        write<int16_t>(rdram, sprite + 6u, in[1]);
        write<int16_t>(rdram, sprite + 0xCu, in[2]);
        write<int16_t>(rdram, sprite + 0xEu, in[3]);
    };
    bool hidden[kBagPageSlots] = {};
    for (int cell = 0; cell < kBagPageSlots; ++cell)
    {
        hidden[cell] = g_filter != 0 && kinds[cell] != 0xFF && !filterShows(kinds[cell]);
        const uint32_t icon = sprites + static_cast<uint32_t>(cell) * kSpriteBytes;
        const uint32_t mark = marks != 0u ? marks + static_cast<uint32_t>(cell) * kSpriteBytes : 0u;
        Kept &state = kept[cell];
        if (hidden[cell] && !state.hidden)
        {
            sizes(icon, state.icon);
            if (mark != 0u)
            {
                sizes(mark, state.mark);
            }
            state.hidden = true;
        }
        if (hidden[cell])
        {
            const int16_t none[4] = {};
            setSizes(icon, none);
            if (mark != 0u)
            {
                setSizes(mark, none);
            }
        }
        else if (state.hidden)
        {
            setSizes(icon, state.icon);
            if (mark != 0u)
            {
                setSizes(mark, state.mark);
            }
            state.hidden = false;
        }
    }
    // The counts: widget 0x77's sub-items (MenuFillItemCounts), 0x20 apart. One shows with its
    // glyphs' size at +0x1C and +0x1E (10 by 16), none at 0 by 0; the game sets them afresh
    // with each page.
    static bool sized[kBagPageSlots] = {};
    static int32_t savedFirst = -1;
    if (savedFirst != first)
    {
        std::memset(sized, 0, sizeof(sized));
        savedFirst = first;
    }
    const uint32_t countWidget = findItemWidget(rdram, g_screen->counts);
    const uint32_t counts = countWidget != 0u ? readU32(rdram, countWidget + kWidgetSubItems) : 0u;
    for (int cell = 0; counts != 0u && cell < kBagPageSlots; ++cell)
    {
        const uint32_t at = counts + static_cast<uint32_t>(cell) * kSpriteBytes;
        int16_t width = 0;
        read(rdram, at + 0x1Cu, width);
        if (hidden[cell] && width != 0)
        {
            sized[cell] = true;
            write<int16_t>(rdram, at + 0x1Cu, 0);
            write<int16_t>(rdram, at + 0x1Eu, 0);
        }
        else if (!hidden[cell] && sized[cell])
        {
            sized[cell] = false;
            write<int16_t>(rdram, at + 0x1Cu, 10);
            write<int16_t>(rdram, at + 0x1Eu, 16);
        }
    }
}

// The page's category, as items_menu.cpp's Arrange orders the kinds: the first item's, and
// a + when the page holds another kind too. Empty for a page with nothing on it.
const char *kindWord(int8_t kind)
{
    switch (kind)
    {
    case 4: return "Heals";
    case 5: case 7: return "Battle";
    case 0: return "Weapon";
    case 1: return "Sub";
    case 2: return "Outfit";
    case 3: return "Shield";
    case 11: return "Parts";
    case 10: return "Relics";
    case 21: return "Foods";
    case 12: case 13: return "Insect";
    default: return "Other";
    }
}

void writePage(uint8_t *rdram)
{
    if (g_pageText == 0u)
    {
        return;
    }
    char text[kDetailBytes] = {};
    int32_t first = 0, last = -1;
    bool overflow = false;
    if (shownPlaces(rdram, first, last, overflow) && !overflow)
    {
        int32_t lowest = last + 1;
        int8_t firstKind = -1;
        bool mixed = false;
        std::vector<int8_t> kinds;
        eachStack(rdram, [&](uint32_t stack) {
            const int32_t place = stackPlace(rdram, stack);
            uint32_t def = 0u;
            int8_t kind = -1;
            if (place < first || place > last || !read(rdram, stack + kStackItem, def) ||
                !read(rdram, def + kDefKind, kind))
            {
                return;
            }
            kinds.push_back(kind);
            if (place < lowest)
            {
                lowest = place;
                firstKind = kind;
            }
        });
        for (const int8_t kind : kinds)
        {
            mixed = mixed || std::strcmp(kindWord(kind), kindWord(firstKind)) != 0;
        }
        if (!kinds.empty())
        {
            std::snprintf(text, sizeof(text), "%s%s", kindWord(firstKind), mixed ? "+" : "");
        }
    }
    std::memcpy(rdram + (g_pageText & 0x1FFFFFFFu), text, sizeof(text));
}

void takePlanUse(const uint8_t *rdram, bool onPlansScreen);

// With RG_PLAN_BOX_LOG set: once for each of the two screens a run, what the screen is made
// of (its widgets, their pictures and texts) and what the Factory's plan table holds, into
// build/plan-box-log.txt. Only reads; nothing on the screen changes.
void logScreenPieces(const uint8_t *rdram)
{
    static const bool wanted = std::getenv("RG_PLAN_BOX_LOG") != nullptr;
    static bool done[2] = {false, false};
    bool &once = done[g_screen->storage ? 1 : 0];
    if (!wanted || once)
    {
        return;
    }
    once = true;
    std::FILE *file = std::fopen("build/plan-box-log.txt", "a");
    if (file == nullptr)
    {
        return;
    }
    const auto hex = [&](uint32_t at, uint32_t bytes) {
        for (uint32_t i = 0u; i < bytes; ++i)
        {
            uint8_t b = 0u;
            read(rdram, at + i, b);
            std::fprintf(file, "%02X%s", b, (i & 3u) == 3u ? " " : "");
        }
    };
    const auto text = [&](uint32_t at) {
        std::string out;
        for (uint32_t i = 0u; i < 32u; ++i)
        {
            uint8_t c = 0u;
            if (at == 0u || !read(rdram, (at & 0x1FFFFFFFu) + i, c) || c == 0u)
            {
                break;
            }
            out += (c >= 32u && c < 127u) ? static_cast<char>(c) : '?';
        }
        return out;
    };
    std::fprintf(file, "== %s, layout %08X\n", g_screen->storage ? "Item Storage" : "Items", g_screen->layout);
    // The plan table, as the game's factory completion (main 0x3E7AE0) reads it.
    const uint32_t world = readU32(rdram, kGameData + kGameDataWorld);
    const uint32_t factory = world != 0u ? readU32(rdram, world + kWorldFactory) : 0u;
    const uint32_t table = factory != 0u ? readU32(rdram, factory + kFactoryPlans) : 0u;
    const uint32_t records = factory != 0u ? readU32(rdram, factory + 0x10u) : 0u;
    int16_t count = 0;
    if (table != 0u)
    {
        read(rdram, table + kPlansCount, count);
    }
    const uint32_t first = table != 0u ? readU32(rdram, table + kPlansFirst) : 0u;
    int owned = 0, finished = 0;
    for (int i = 0; first != 0u && i < count && i < 512; ++i)
    {
        uint8_t flags = 0u;
        read(rdram, first + static_cast<uint32_t>(i) * kPlanStride + kPlanFlags, flags);
        owned += (flags & rg::menuequip::logic::kPlanOwned) != 0u ? 1 : 0;
        finished += (flags & rg::menuequip::logic::kPlanFinished) != 0u ? 1 : 0;
    }
    std::fprintf(file, "plans: world %08X factory %08X table %08X records %08X count %d first %08X owned %d finished %d\n",
                 world, factory, table, records, count, first, owned, finished);
    if (table != 0u)
    {
        std::fprintf(file, "table +80: ");
        hex(table + 0x80u, 16u);
        std::fprintf(file, "\n");
    }
    if (records != 0u)
    {
        std::fprintf(file, "records +80: ");
        hex(records + 0x80u, 16u);
        std::fprintf(file, "\n");
    }
    // The screen's widgets, in the order they are drawn.
    uint32_t node = readU32(rdram, readU32(rdram, g_screen->layout));
    for (int guard = 0; node != 0u && guard < 512; ++guard)
    {
        const uint32_t widget = readU32(rdram, node);
        if (widget == 0u)
        {
            break;
        }
        uint16_t id = 0u, parent = 0u, flags = 0u;
        float x = 0.0f, y = 0.0f;
        read(rdram, widget, id);
        read(rdram, widget + kWidgetParent, parent);
        read(rdram, widget + kWidgetX, x);
        read(rdram, widget + kWidgetY, y);
        read(rdram, widget + kWidgetFlags, flags);
        const uint32_t sprites = readU32(rdram, widget + kWidgetSprites);
        const uint32_t texts = readU32(rdram, widget + kWidgetTexts);
        int spriteCount = 0;
        for (; sprites != 0u && spriteCount < 64; ++spriteCount)
        {
            int16_t at = -1;
            read(rdram, sprites + static_cast<uint32_t>(spriteCount) * 0x20u, at);
            if (at == -1)
            {
                break;
            }
        }
        std::fprintf(file, "widget %04X parent %04X at %.0f,%.0f flags %04X sprites %d\n", id, parent, x, y, flags, spriteCount);
        for (int i = 0; i < spriteCount && i < 12; ++i)
        {
            std::fprintf(file, "  sprite %d: ", i);
            hex(sprites + static_cast<uint32_t>(i) * 0x20u, 0x20u);
            std::fprintf(file, "\n");
        }
        for (int i = 0; texts != 0u && i < 4; ++i)
        {
            const uint32_t entry = texts + static_cast<uint32_t>(i) * kTextBytes;
            int16_t tx = -1, ty = 0;
            read(rdram, entry, tx);
            if (tx == -1)
            {
                break;
            }
            read(rdram, entry + 2u, ty);
            std::fprintf(file, "  text %d,%d style %08X colour %08X \"%s\"\n", tx, ty, readU32(rdram, entry + 8u),
                         readU32(rdram, entry + 0xCu), text(readU32(rdram, entry + kTextString)).c_str());
        }
        node = readU32(rdram, node + 8u);
    }
    std::fclose(file);
}

// "Sells for 320. Plans: Foo, Bar" for the item under the cursor.
void writeDetail(uint8_t *rdram)
{
    // Once each time the screen comes up: a save made before an update, or another save just
    // loaded, gets its own plans without the Factory's plans screen opened first.
    if (!g_planUseFresh)
    {
        g_planUseFresh = true;
        logScreenPieces(rdram);
        if (!g_discPlansRead)
        {
            takePlanUse(rdram, false);
        }
    }
    int32_t first = 0, last = -1;
    bool overflow = false;
    const uint32_t entry = findEntryIn(rdram, g_screen->grids, g_screen->gridTag);
    int16_t column = 0, row = 0;
    read(rdram, entry + 0x14u, column);
    read(rdram, entry + 0x16u, row);
    uint32_t def = 0u;
    if (shownPlaces(rdram, first, last, overflow))
    {
        const int32_t cursor = first + row * 8 + column;
        eachStack(rdram, [&](uint32_t stack) {
            if (stackPlace(rdram, stack) == cursor)
            {
                def = readU32(rdram, stack + kStackData);
            }
        });
    }
    if (def == g_detailDef)
    {
        return;
    }
    g_detailDef = def;
    char plansLine[kDetailBytes] = {}, priceLine[kDetailBytes] = {};
    if (def != 0u)
    {
        int16_t id = -1, price = 0;
        uint8_t kind = 0u;
        read(rdram, def, id);
        read(rdram, def + kDefSellPrice, price);
        read(rdram, def + kDefKind, kind);
        if (price > 0)
        {
            std::snprintf(priceLine, sizeof(priceLine), "Sells\n%d", price);
        }
        // Equipment has its owner's tag on that line.
        const auto found = g_planUse.find(id);
        if (kind > 3u && found != g_planUse.end() && !found->second.empty())
        {
            if (found->second.size() > 1u)
            {
                std::snprintf(plansLine, sizeof(plansLine), "Plan: %.13s +%d", found->second[0].c_str(), static_cast<int>(found->second.size()) - 1);
            }
            else
            {
                std::snprintf(plansLine, sizeof(plansLine), "Plan: %.16s", found->second[0].c_str());
            }
        }
    }
    std::memcpy(rdram + (g_detailText & 0x1FFFFFFFu), plansLine, sizeof(plansLine));
    std::memcpy(rdram + (g_priceText & 0x1FFFFFFFu), priceLine, sizeof(priceLine));
}

// The plan box's widget (in g_planBox), or 0.
uint32_t planBoxWidget()
{
    return g_planBox != 0u ? g_planBox + kNodeBytes + 4u : 0u;
}

void hidePlanBox(uint8_t *rdram)
{
    g_planBoxShown = false;
    const uint32_t widget = planBoxWidget();
    uint16_t id = 0u, flags = 0u;
    if (widget != 0u && read(rdram, widget, id) && id == kPlanBoxId && read(rdram, widget + kWidgetFlags, flags))
    {
        write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(flags | 1u));
    }
}

// A node of the screen's list by its widget's id, and the list's first node.
uint32_t nodeOf(const uint8_t *rdram, uint32_t list, uint16_t id)
{
    uint32_t node = readU32(rdram, list);
    for (int guard = 0; node != 0u && guard < 4096; ++guard, node = readU32(rdram, node + kNodeNext))
    {
        const uint32_t widget = readU32(rdram, node);
        uint16_t widgetId = 0u;
        if (widget != 0u && read(rdram, widget, widgetId) && widgetId == id)
        {
            return node;
        }
    }
    return 0u;
}

// The box in the screen's list, just before the hand, made from the item box when the screen
// has made a new list. 0 where the screen hasn't the pieces it needs.
uint32_t planBoxIn(uint8_t *rdram, uint32_t list)
{
    const uint32_t hand = nodeOf(rdram, list, kStorageHand);
    const uint32_t itemBox = nodeOf(rdram, list, kStorageItemBox);
    const uint32_t widget = planBoxWidget();
    if (hand == 0u || itemBox == 0u || widget == 0u)
    {
        return 0u;
    }
    const uint32_t before = readU32(rdram, hand + kNodeBack);
    if (before == g_planBox)
    {
        return widget;
    }
    if (before == 0u || readU32(rdram, before + kNodeNext) != hand)
    {
        return 0u;
    }
    const uint32_t from = readU32(rdram, itemBox);
    std::memcpy(rdram + (widget & 0x1FFFFFFFu), rdram + (from & 0x1FFFFFFFu), kWidgetBytes);
    write<uint16_t>(rdram, widget, kPlanBoxId);
    for (uint32_t link = kWidgetLinks; link < kWidgetBytes; link += 4u)
    {
        write<uint32_t>(rdram, widget + link, 0u);
    }
    write<uint32_t>(rdram, widget + kWidgetParentLink, 0u);
    write<uint32_t>(rdram, widget + kWidgetSprites, 0u);
    write<uint32_t>(rdram, widget + kWidgetTexts, 0u);
    uint16_t flags = 0u;
    read(rdram, widget + kWidgetFlags, flags);
    write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(flags | 1u));
    write<uint32_t>(rdram, g_planBox, widget);
    write<uint32_t>(rdram, g_planBox + kNodeBack, before);
    write<uint32_t>(rdram, g_planBox + kNodeNext, hand);
    write<uint32_t>(rdram, before + kNodeNext, g_planBox);
    write<uint32_t>(rdram, hand + kNodeBack, g_planBox);
    return widget;
}

int planTextWidth(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const std::string &text)
{
    const uint32_t sizes = g_planScratch, at = sizes + 16u;
    std::memset(rdram + (sizes & 0x1FFFFFFFu), 0, kScratchBytes);
    std::memcpy(rdram + (at & 0x1FFFFFFFu), text.c_str(), std::min<size_t>(text.size(), kScratchBytes - 17u));
    rg::callGame(rdram, ctx, runtime, kStyleInit, {kStyle, kFont});
    rg::callGame(rdram, ctx, runtime, kMeasure, {kStyle, at, sizes, sizes + 4u});
    int32_t width = 0;
    read(rdram, sizes, width);
    return width;
}

// Item Storage: the plans of the item under the cursor in the box, under its row or over it.
void placePlanBox(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    namespace logic = rg::menuequip::logic;
    g_planBoxShown = false;
    if (!g_screen->storage || g_planBox == 0u || g_planScratch == 0u)
    {
        return;
    }
    const uint32_t widget = planBoxIn(rdram, readU32(rdram, g_screen->layout));
    if (widget == 0u)
    {
        return;
    }
    // Shown only once it is in the list: from here on the plan line is the box's.
    g_planBoxShown = true;
    std::vector<std::string> names;
    if (g_detailDef != 0u && g_detailDef != 0xFFFFFFFFu)
    {
        int16_t id = -1;
        uint8_t kind = 0u;
        read(rdram, g_detailDef, id);
        read(rdram, g_detailDef + kDefKind, kind);
        const auto found = g_planUse.find(id);
        if (kind > 3u && found != g_planUse.end())
        {
            names = found->second;
        }
    }
    const uint32_t entry = findEntryIn(rdram, g_screen->grids, g_screen->gridTag);
    int16_t row = -1;
    read(rdram, entry + 0x16u, row);
    uint16_t flags = 0u;
    read(rdram, widget + kWidgetFlags, flags);
    const auto hide = [&]() { write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(flags | 1u)); };
    const uint32_t itemBox = readU32(rdram, nodeOf(rdram, readU32(rdram, g_screen->layout), kStorageItemBox));
    const uint32_t from = itemBox != 0u ? readU32(rdram, itemBox + kWidgetSprites) : 0u;
    if (names.empty() || row < 0 || row > 4 || from == 0u)
    {
        hide();
        return;
    }
    // As faded in as the item box is (it fades in with the screen).
    write<uint32_t>(rdram, widget + kWidgetAlpha, readU32(rdram, itemBox + kWidgetAlpha));
    write<uint32_t>(rdram, widget + kWidgetAlphaTarget, readU32(rdram, itemBox + kWidgetAlphaTarget));
    // Laid out again only when the item or its row changed: measuring takes the game's calls.
    static uint64_t shownKey = ~0ull;
    const uint64_t key = (static_cast<uint64_t>(g_detailDef) << 8) | static_cast<uint64_t>(row);
    if (key == shownKey && readU32(rdram, widget + kWidgetSprites) != 0u)
    {
        write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(flags & ~1u));
        return;
    }
    // The item box's frame: its pieces and its size.
    uint32_t count = 0u;
    int frameWidth = 0, frameHeight = 0;
    for (; count < kPlanBoxSprites; ++count)
    {
        int16_t at[4] = {-1, 0, 0, 0};
        read(rdram, from + count * kSpriteBytes, at);
        if (at[0] == -1)
        {
            break;
        }
        frameWidth = std::max(frameWidth, at[0] + at[2]);
        frameHeight = std::max(frameHeight, at[1] + at[3]);
    }
    if (count == 0u || frameWidth < 64 || frameHeight < 40)
    {
        hide();
        return;
    }
    const std::string text = logic::planText(
        names, [&](const std::string &line) { return planTextWidth(rdram, ctx, runtime, line); }, frameWidth - 2 * kPlanBoxTextX);
    uint32_t &kept = g_planBoxStrings[text];
    if (kept == 0u && runtime != nullptr && (kept = runtime->guestCalloc(1, static_cast<uint32_t>(text.size() + 1u))) != 0u)
    {
        std::memcpy(rdram + (kept & 0x1FFFFFFFu), text.c_str(), text.size() + 1u);
    }
    if (kept == 0u)
    {
        hide();
        return;
    }
    const int lines = 1 + static_cast<int>(std::count(text.begin(), text.end(), '\n'));
    const int height = logic::planBoxHeight(lines);
    const int top = logic::planBoxTop(row, height);
    // The frame's pieces, the bottom ones moved and the middle ones stretched to the box's size.
    const uint32_t sprites = widget + kWidgetBytes + 0xCu;
    const uint32_t texts = sprites + (kPlanBoxSprites + 1u) * kSpriteBytes;
    for (uint32_t i = 0u; i < count; ++i)
    {
        const uint32_t to = sprites + i * kSpriteBytes;
        std::memcpy(rdram + (to & 0x1FFFFFFFu), rdram + ((from + i * kSpriteBytes) & 0x1FFFFFFFu), kSpriteBytes);
        int16_t at[4];
        read(rdram, to, at);
        logic::stretchPiece(at, frameWidth, frameHeight, 0, height - frameHeight);
        std::memcpy(rdram + (to & 0x1FFFFFFFu), at, sizeof(at));
    }
    write<int16_t>(rdram, sprites + count * kSpriteBytes, -1);
    write<int16_t>(rdram, texts, static_cast<int16_t>(kPlanBoxTextX));
    write<int16_t>(rdram, texts + 2u, static_cast<int16_t>(logic::planTextY(height, lines)));
    write<uint32_t>(rdram, texts + kTextString, kept);
    write<uint32_t>(rdram, texts + 8u, kTextStyle);
    write<uint32_t>(rdram, texts + 0xCu, kPlanBoxColour);
    write<int16_t>(rdram, texts + kTextBytes, -1);
    // Where the item box stands across, at the row's height.
    float x = 0.0f;
    read(rdram, itemBox + kWidgetX, x);
    const float y = static_cast<float>(top);
    write(rdram, widget + kWidgetX, x);
    write(rdram, widget + kWidgetTargetX, x);
    write(rdram, widget + kWidgetY, y);
    write(rdram, widget + kWidgetTargetY, y);
    write<uint32_t>(rdram, widget + kWidgetSprites, sprites);
    write<uint32_t>(rdram, widget + kWidgetTexts, texts);
    write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(flags & ~1u));
    shownKey = key;
}

void savePlanUse()
{
    std::ofstream file(kPlanUseFile, std::ios::trunc);
    for (const auto &[id, names] : g_planUse)
    {
        for (const std::string &name : names)
        {
            file << id << '|' << name << '\n';
        }
    }
}

void loadPlanUse()
{
    std::ifstream file(kPlanUseFile);
    std::string line;
    while (std::getline(file, line))
    {
        const size_t bar = line.find('|');
        if (bar != std::string::npos)
        {
            g_planUse[std::atoi(line.c_str())].push_back(line.substr(bar + 1u));
        }
    }
}

// Which owned plans that are still to make name each item, from the Factory's table: false
// when the table can't be read.
bool readPlanUse(const uint8_t *rdram, std::map<int, std::vector<std::string>> &use)
{
    const uint32_t factory = readU32(rdram, readU32(rdram, readU32(rdram, kGameData + kGameDataWorld) + kWorldFactory) + kFactoryPlans);
    int16_t plans = 0;
    read(rdram, factory + kPlansCount, plans);
    const uint32_t firstPlan = readU32(rdram, factory + kPlansFirst);
    if (factory == 0u || firstPlan == 0u)
    {
        return false;
    }
    for (int index = 0; factory != 0u && firstPlan != 0u && index < plans && index < 512; ++index)
    {
        const uint32_t plan = firstPlan + static_cast<uint32_t>(index) * kPlanStride;
        uint8_t flags = 0u;
        int16_t rows = 0;
        read(rdram, plan + kPlanFlags, flags);
        read(rdram, plan + kPlanRowCount, rows);
        const uint32_t rowsAt = readU32(rdram, plan + kPlanRows);
        const uint32_t name = readU32(rdram, readU32(rdram, plan + kPlanProduct) + kProductPlanName) & 0x1FFFFFFFu;
        if (!rg::menuequip::logic::planStillToMake(flags) || rowsAt == 0u || name == 0u || name >= PS2_RAM_SIZE)
        {
            continue;
        }
        for (int rowIndex = 0; rowIndex < rows && rowIndex < kMostPlanRows; ++rowIndex)
        {
            const uint32_t rowAt = rowsAt + static_cast<uint32_t>(rowIndex) * kPlanRowStride;
            int16_t rowId = -1;
            uint8_t rowFlags = 0u;
            read(rdram, readU32(rdram, rowAt), rowId);
            read(rdram, rowAt + kPlanRowFlags, rowFlags);
            if (rowFlags & 1u)
            {
                use[rowId].emplace_back(reinterpret_cast<const char *>(rdram + name));
            }
        }
    }
    return true;
}

// The kept list from the Factory's table, where takePlanList says so; saved when it changed.
void takePlanUse(const uint8_t *rdram, bool onPlansScreen)
{
    std::map<int, std::vector<std::string>> use;
    const bool tableRead = readPlanUse(rdram, use);
    if (rg::menuequip::logic::takePlanList(tableRead, onPlansScreen, use.empty()) && use != g_planUse)
    {
        g_planUse = std::move(use);
        savePlanUse();
    }
}

// The plans from the disc and the save's own flags, each time Items or Item Storage comes up: no
// Factory opened first, and no list kept from another save.
void takeDiscPlans(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    namespace logic = rg::menuequip::logic;
    if (g_planUseFresh)
    {
        return;
    }
    static const std::vector<uint8_t> pack = rg::bestiary::readDiscFile("rc\\param\\purpose\\factory_2_en.pac");
    static const std::vector<logic::DiscPlan> plans = logic::discPlans(logic::discRows(pack, "factory_plan_param"));
    static const std::vector<logic::DiscHint> hints = logic::discHints(logic::discRows(pack, "factory_hint_param"));
    const uint32_t state = readU32(rdram, kGameData + kGameDataState);
    const uint32_t items = readU32(rdram, readU32(rdram, readU32(rdram, kGameData + kGameDataWorld) + 0x40u) + 8u);
    const uint32_t find = items != 0u ? readU32(rdram, readU32(rdram, items) + 0x70u) : 0u;
    g_discPlansRead = !plans.empty() && !hints.empty() && state != 0u && find != 0u;
    if (!g_discPlansRead)
    {
        static bool told = false;
        if (!std::exchange(told, true))
        {
            std::fprintf(stderr, "[plans] not read from the disc: file %zu bytes, %zu plans, %zu hints, save %08X, products %08X\n",
                         pack.size(), plans.size(), hints.size(), state, find);
        }
        return; // the Factory's table and the kept list, as before
    }
    std::map<int, uint32_t> found;
    const auto product = [&](int id) {
        const auto [at, fresh] = found.try_emplace(id, 0u);
        if (fresh)
        {
            at->second = rg::callGame(rdram, ctx, runtime, find, {items, static_cast<uint32_t>(id)}) & 0x1FFFFFFFu;
        }
        return at->second;
    };
    // StateFlagTest's bits, and the progress of the product's group (0x3CBC20): begun is made.
    const auto has = [&](int flag) {
        uint8_t bits = 0u;
        return flag >= 0 && flag < 0x800 && read(rdram, state + 0x28u + static_cast<uint32_t>(flag) / 8u, bits) &&
               (bits >> (flag & 7) & 1) != 0;
    };
    const auto finished = [&](int id) {
        int8_t group = -1, progress = -1;
        const uint32_t def = product(id);
        return def != 0u && read(rdram, def + 0x1Eu, group) && group >= 0 && group < 0x40 &&
               read(rdram, state + 0x840u + static_cast<uint32_t>(group), progress) && progress >= 0;
    };
    const auto name = [&](int id) {
        const uint32_t def = product(id), text = def != 0u ? readU32(rdram, def + kProductPlanName) & 0x1FFFFFFFu : 0u;
        return text != 0u && text + 64u < PS2_RAM_SIZE
                   ? std::string(reinterpret_cast<const char *>(rdram + text), strnlen(reinterpret_cast<const char *>(rdram + text), 63u))
                   : std::string();
    };
    g_planUse = logic::plansByItem(plans, hints, has, finished, name);
    if (std::getenv("RG_PLAN_BOX_LOG") != nullptr)
    {
        std::fprintf(stderr, "[plans] %zu plans, %zu hints on the disc; items named by plans to make: %zu\n", plans.size(), hints.size(), g_planUse.size());
        for (const auto &[id, names] : g_planUse)
            for (const std::string &called : names)
                std::fprintf(stderr, "[plans] %d|%s\n", id, called.c_str());
    }
}

// The Factory's plans screen is being built: the table is there.
void blueprintGridBuild(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    takePlanUse(rdram, true);
    g_blueprintGridBuild(rdram, ctx, runtime);
}

// Everything held is now seen, or (the first time since a load) was there already.
void refreshNewItems(uint8_t *rdram)
{
    g_newStacks.clear();
    std::set<uint64_t> now;
    eachStack(rdram, [&](uint32_t stack) { now.insert(stackKey(rdram, stack)); });
    if (g_seenValid)
    {
        for (const uint64_t key : now)
        {
            if (g_seenStacks.count(key) == 0u)
            {
                g_newStacks.insert(key);
            }
        }
    }
    g_seenStacks = std::move(now);
    g_seenValid = true;
}

// A loaded save's items are that save's.
void saveSetLastSlot(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_seenValid = false;
    g_newStacks.clear();
    g_saveSetLastSlot(rdram, ctx, runtime);
}

// Strategy: the buttons of what's up. Shown again each frame while it stays up.
void tacticsHint(uint8_t *rdram, int first, int count)
{
    if (g_quick.load(std::memory_order_relaxed))
    {
        g_hintFirst = first;
        g_hintCount = count;
        g_hintX = kHintXAllies;
        g_hintY = kHintY;
        setHint(rdram, true);
        g_tacticsHint = true;
    }
}

void tacticsMember(uint8_t *r, R5900Context *c, PS2Runtime *p)
{
    tacticsHint(r, kTacticsMemberFirst, kTacticsMemberCount);
    g_tacticsMember(r, c, p);
}

void tacticsCommand(uint8_t *r, R5900Context *c, PS2Runtime *p)
{
    tacticsHint(r, kTacticsCommandFirst, kTacticsCommandCount);
    g_tacticsCommand(r, c, p);
}

void tacticsAbility(uint8_t *r, R5900Context *c, PS2Runtime *p)
{
    tacticsHint(r, kTacticsAbilityFirst, kTacticsAbilityCount);
    g_tacticsAbility(r, c, p);
}

void hideItemHints(uint8_t *rdram)
{
    hidePlanBox(rdram);
    if (g_itemNameWidget != 0u && g_itemNameTexts != 0u &&
        readU32(rdram, g_itemNameWidget + kWidgetTexts) == g_itemHintList)
    {
        // With the lines as the game has them now: it wrote them in ours meanwhile.
        for (uint32_t line = 0u; line < static_cast<uint32_t>(kItemNameLines); ++line)
        {
            int16_t x = -1;
            uint8_t entry[kTextBytes] = {};
            read(rdram, g_itemNameTexts + line * kTextBytes, x);
            if (x == -1 || !read(rdram, g_itemHintList + line * kTextBytes, entry))
            {
                break;
            }
            std::memcpy(rdram + ((g_itemNameTexts + line * kTextBytes) & 0x1FFFFFFFu), entry, sizeof(entry));
        }
        write<uint32_t>(rdram, g_itemNameWidget + kWidgetTexts, g_itemNameTexts);
    }
    g_itemNameWidget = 0u;
    g_itemNameTexts = 0u;
    const uint32_t icons = findItemWidget(rdram, g_screen->icons);
    if (icons != 0u && readU32(rdram, icons + kWidgetTexts) == g_itemButtonList)
    {
        write<uint32_t>(rdram, icons + kWidgetTexts, 0u);
    }
}

// Where a widget is on the screen, through its parents.
void widgetAt(const uint8_t *rdram, uint32_t widget, float &atX, float &atY)
{
    atX = atY = 0.0f;
    for (int guard = 0; widget != 0u && guard < 16; ++guard)
    {
        float x = 0.0f, y = 0.0f;
        uint16_t parent = 0u;
        read(rdram, widget + kWidgetX, x);
        read(rdram, widget + kWidgetY, y);
        read(rdram, widget + kWidgetParent, parent);
        atX += x;
        atY += y;
        widget = parent != 0u ? findItemWidget(rdram, parent) : 0u;
    }
}

// The hints from g_hintFirst on, and with page the page's category.
void showItemButtons(uint8_t *rdram, bool page)
{
    const uint32_t icons = findItemWidget(rdram, g_screen->icons);
    if (icons == 0u || g_itemButtonList == 0u)
    {
        return;
    }
    const uint32_t texts = readU32(rdram, icons + kWidgetTexts);
    if (texts != 0u && texts != g_itemButtonList)
    {
        return;
    }
    float atX = 0.0f, atY = 0.0f;
    widgetAt(rdram, icons, atX, atY);
    int count = 0;
    const auto add = [&](int x, int y, uint32_t text, uint32_t colour) {
        const uint32_t entry = g_itemButtonList + static_cast<uint32_t>(count++) * kTextBytes;
        write<int16_t>(rdram, entry, static_cast<int16_t>(x - static_cast<int>(atX)));
        write<int16_t>(rdram, entry + 2u, static_cast<int16_t>(y - static_cast<int>(atY)));
        write<uint32_t>(rdram, entry + kTextString, text);
        write<uint32_t>(rdram, entry + 8u, kTextStyle);
        write<uint32_t>(rdram, entry + 0xCu, colour);
    };
    for (int index = g_hintFirst; index < g_hintFirst + g_hintCount; ++index)
    {
        add(kItemHintX + kHintCells[index].x, kItemHintY + kHintCells[index].y, g_hintStrings[index], kTextColour);
    }
    if (page && g_pageText != 0u)
    {
        add(kItemHintX, g_screen->pageY, g_pageText, kDetailColour);
    }
    write<int16_t>(rdram, g_itemButtonList + static_cast<uint32_t>(count) * kTextBytes, -1);
    write<uint32_t>(rdram, icons + kWidgetTexts, g_itemButtonList);
}

void showItemHints(uint8_t *rdram)
{
    // The filter's word, and the items it dims.
    std::snprintf(reinterpret_cast<char *>(rdram + (g_hintStrings[kFilterCell] & 0x1FFFFFFFu)), 10u, "%s", kFilterNames[g_filter]);
    std::snprintf(reinterpret_cast<char *>(rdram + (g_hintStrings[kStorageFilterCell] & 0x1FFFFFFFu)), 10u, "%s", g_filter == 0 ? "Show" : kFilterNames[g_filter]);
    applyFilter(rdram);
    if (g_pageText != 0u)
    {
        writePage(rdram);
    }
    if (!g_hintsShown.load(std::memory_order_relaxed) || rg::alchemaxalmanac::visiting())
    {
        hideItemHints(rdram);
        return;
    }
    showItemButtons(rdram, true);
    const uint32_t widget = findItemWidget(rdram, g_screen->name);
    if (widget == 0u || g_itemHintList == 0u)
    {
        return;
    }
    const uint32_t texts = readU32(rdram, widget + kWidgetTexts);
    if (texts != g_itemHintList)
    {
        if (texts == 0u)
        {
            return;
        }
        g_itemNameWidget = widget;
        g_itemNameTexts = texts;
    }
    if (g_itemNameTexts == 0u)
    {
        return;
    }
    // The game's own lines first, as they are now.
    int lines = 0;
    for (; lines < kItemNameLines; ++lines)
    {
        int16_t x = -1;
        read(rdram, g_itemNameTexts + static_cast<uint32_t>(lines) * kTextBytes, x);
        if (x == -1)
        {
            break;
        }
    }
    if (lines == 0)
    {
        return;
    }
    if (texts != g_itemHintList)
    {
        std::memcpy(rdram + (g_itemHintList & 0x1FFFFFFFu), rdram + (g_itemNameTexts & 0x1FFFFFFFu),
                    static_cast<size_t>(lines) * kTextBytes);
        write<uint32_t>(rdram, widget + kWidgetTexts, g_itemHintList);
    }
    float atX = 0.0f, atY = 0.0f;
    widgetAt(rdram, widget, atX, atY);
    uint8_t entry[kTextBytes] = {};
    read(rdram, g_itemNameTexts, entry);
    int count = lines;
    // The selected item's details.
    if (g_detailText != 0u && g_priceText != 0u)
    {
        writeDetail(rdram);
        const struct
        {
            int x, y;
            uint32_t text;
        } lines2[] = {{kPlansX, kPlansY, g_detailText}, {kItemHintX, kPriceY, g_priceText}};
        for (const auto &line : lines2)
        {
            if (g_screen->storage && line.text == g_priceText)
            {
                continue; // the buttons stand there
            }
            if (g_screen->storage && line.text == g_detailText && g_planBoxShown)
            {
                continue; // the plan box has the plans
            }
            const int16_t x = static_cast<int16_t>(line.x - static_cast<int>(atX));
            const int16_t y = static_cast<int16_t>(line.y - static_cast<int>(atY));
            std::memcpy(entry, &x, sizeof(x));
            std::memcpy(entry + 2, &y, sizeof(y));
            std::memcpy(entry + kTextString, &line.text, sizeof(line.text));
            std::memcpy(entry + 0xC, &kDetailColour, sizeof(kDetailColour));
            std::memcpy(rdram + ((g_itemHintList + static_cast<uint32_t>(count) * kTextBytes) & 0x1FFFFFFFu), entry, sizeof(entry));
            ++count;
        }
    }
    // What's new on this page.
    int32_t first = 0, last = -1;
    bool overflow = false;
    if (g_newWord != 0u && !g_screen->storage && shownPlaces(rdram, first, last, overflow))
    {
        eachStack(rdram, [&](uint32_t stack) {
            const int32_t place = stackPlace(rdram, stack);
            if (place < first || place > last || place - first >= kBagPageSlots || count >= kItemNameLines + kMostItemHints + kBagPageSlots + 3 ||
                g_newStacks.count(stackKey(rdram, stack)) == 0u)
            {
                return;
            }
            const int cell = place - first;
            const int16_t x = static_cast<int16_t>(kNewFirstX + (cell % 8) * kNewCellWidth - static_cast<int>(atX));
            const int16_t y = static_cast<int16_t>(kNewFirstY + (cell / 8) * kNewCellHeight - static_cast<int>(atY));
            std::memcpy(entry, &x, sizeof(x));
            std::memcpy(entry + 2, &y, sizeof(y));
            std::memcpy(entry + kTextString, &g_newWord, sizeof(g_newWord));
            std::memcpy(entry + 0xC, &kNewColour, sizeof(kNewColour));
            std::memcpy(rdram + ((g_itemHintList + static_cast<uint32_t>(count) * kTextBytes) & 0x1FFFFFFFu), entry, sizeof(entry));
            ++count;
        });
    }
    write<int16_t>(rdram, g_itemHintList + static_cast<uint32_t>(count) * kTextBytes, -1);
}

// The line naming Square, in the corner the list uses for "name: Lv. n". This
// screen has nothing else there.
void setHint(uint8_t *rdram, bool show)
{
    show = show && g_hintsShown.load(std::memory_order_relaxed);
    const uint32_t widget = findWidget(rdram, kHintWidget);
    if (widget == 0u || g_hintList == 0u || g_noSprites == 0u)
    {
        return;
    }
    const uint32_t texts = readU32(rdram, widget + kWidgetTexts);
    if (show && texts != g_hintList)
    {
        if (texts == 0u)
        {
            return;
        }
        g_savedTexts = texts;
        g_savedSprites = readU32(rdram, widget + kWidgetSprites);
        read(rdram, widget + kWidgetParent, g_hintParent);
        write<uint32_t>(rdram, widget + kWidgetTexts, g_hintList);
        write<uint32_t>(rdram, widget + kWidgetSprites, g_noSprites);
        write<uint16_t>(rdram, widget + kWidgetParent, 0u);
    }
    else if (!show && texts == g_hintList)
    {
        write<uint32_t>(rdram, widget + kWidgetTexts, g_savedTexts);
        write<uint32_t>(rdram, widget + kWidgetSprites, g_savedSprites);
        write<uint16_t>(rdram, widget + kWidgetParent, g_hintParent);
    }
    const float y = show ? g_hintY : kHintHiddenY;
    write<float>(rdram, widget + kWidgetX, g_hintX);
    write<float>(rdram, widget + kWidgetY, y);
    write<float>(rdram, widget + kWidgetTargetX, g_hintX);
    write<float>(rdram, widget + kWidgetTargetY, y);
    uint16_t flags = 0u;
    read(rdram, widget + kWidgetFlags, flags);
    write<uint16_t>(rdram, widget + kWidgetFlags, static_cast<uint16_t>(show ? flags & ~1u : flags | 1u));
    if (!show)
    {
        return;
    }
    write<float>(rdram, widget + kWidgetAlpha, 1.0f);
    write<float>(rdram, widget + kWidgetAlphaTarget, 1.0f);
    // Each cell as the list's own first text, moved, with its words.
    uint8_t entry[kTextBytes] = {};
    if (!read(rdram, g_savedTexts, entry))
    {
        return;
    }
    int16_t x = 0, top = 0;
    std::memcpy(&x, entry, sizeof(x));
    std::memcpy(&top, entry + 2, sizeof(top));
    for (int index = 0; index < g_hintCount; ++index)
    {
        const HintCell &cell = kHintCells[g_hintFirst + index];
        const int16_t cellX = static_cast<int16_t>(x + cell.x);
        const int16_t cellY = static_cast<int16_t>(top + cell.y);
        const uint32_t string = g_hintStrings[g_hintFirst + index];
        std::memcpy(entry, &cellX, sizeof(cellX));
        std::memcpy(entry + 2, &cellY, sizeof(cellY));
        std::memcpy(entry + kTextString, &string, sizeof(string));
        std::memcpy(rdram + ((g_hintList + static_cast<uint32_t>(index) * kTextBytes) & 0x1FFFFFFFu), entry, sizeof(entry));
    }
    write<int16_t>(rdram, g_hintList + static_cast<uint32_t>(g_hintCount) * kTextBytes, -1);
}

// The next of Square's calls: the game's function, returning to our hook.
void call(R5900Context *ctx, Step next, uint32_t function)
{
    g_step = next;
    setReg(ctx, 31, kSlotSelectState);
    ctx->pc = function;
}

void nextSlot(uint8_t *rdram, R5900Context *ctx);

void finish(uint8_t *rdram, R5900Context *ctx)
{
    if (g_changed)
    {
        setReg(ctx, 4, readU32(rdram, kMenu));
        setReg(ctx, 5, g_index);
        call(ctx, Step::Stats, kShowCharaStats);
        return;
    }
    setReg(ctx, 4, readU32(rdram, kMenuLayout));
    setReg(ctx, 5, kNoticeWidget);
    setReg(ctx, 6, g_textSame);
    setReg(ctx, 7, 0u);
    call(ctx, Step::Text, kUiSetTextString);
}

void nextSlot(uint8_t *rdram, R5900Context *ctx)
{
    if (g_slot == 0 && g_firstLocked)
    {
        g_slot = 1;
    }
    if (g_slot >= kBestSlots)
    {
        finish(rdram, ctx);
        return;
    }
    setReg(ctx, 4, readU32(rdram, kMenu));
    setReg(ctx, 5, static_cast<uint32_t>(g_slot));
    call(ctx, Step::Fill, kCandidatesFill);
}

uint32_t virtualFunction(const uint8_t *rdram, uint32_t object, uint32_t offset)
{
    return readU32(rdram, readU32(rdram, object) + offset);
}

// a0 the state machine, a1 whether the state has just begun. Also where Square's
// calls come back to. They run on the state's stack, whose frame isn't made yet,
// and leave as the state would, returning 1.
void slotSelect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t v0 = getRegU32(ctx, 2);
    switch (g_step)
    {
    case Step::Idle:
        if (g_quick.load(std::memory_order_relaxed))
        {
            g_hintFirst = kSlotsFirst;
            g_hintCount = kSlotsCount;
            g_hintX = kHintXSlots;
            g_hintY = kHintY;
            setHint(rdram, true);
        }
        if (g_quick.load(std::memory_order_relaxed) && pressed(rdram, kL1 | kR1))
        {
            // The character grid's own callback takes L1 and R1 and redraws the
            // panel; then the state starts again, for the new character's slot.
            const uint32_t member = findEntry(rdram, kMemberTag);
            if (member != 0u)
            {
                g_savedRa = getRegU32(ctx, 31);
                g_savedState = getRegU32(ctx, 4);
                setReg(ctx, 4, member + 4u);
                call(ctx, Step::Switched, kPartyCursorCallback);
                return;
            }
        }
        if (!g_quick.load(std::memory_order_relaxed) || !squarePressed(rdram) || g_textChanged == 0u)
        {
            g_slotSelect(rdram, ctx, runtime);
            return;
        }
        g_savedRa = getRegU32(ctx, 31);
        g_slot = 0;
        g_firstLocked = false;
        g_changed = false;
        setReg(ctx, 4, readU32(rdram, kMenu));
        call(ctx, Step::Index, kMenuGetCursorIndex);
        return;
    case Step::Index:
        g_index = v0;
        setReg(ctx, 4, readU32(rdram, kGameData + kGameDataParty));
        setReg(ctx, 5, g_index);
        call(ctx, Step::Chara, kPartyGetSlotChara);
        return;
    case Step::Chara:
    {
        g_chara = v0;
        int32_t id = -1;
        if (g_chara == 0u)
        {
            finish(rdram, ctx);
            return;
        }
        if (read(rdram, g_chara + kCharaId, id) && id == 0)
        {
            setReg(ctx, 4, readU32(rdram, kGameData + kGameDataState));
            setReg(ctx, 5, kFlagFirstSlotLocked);
            call(ctx, Step::Flag, kStateFlagTest);
            return;
        }
        nextSlot(rdram, ctx);
        return;
    }
    case Step::Flag:
        g_firstLocked = v0 != 0u;
        nextSlot(rdram, ctx);
        return;
    case Step::Fill:
    {
        sortCandidates(rdram);
        const uint32_t menu = readU32(rdram, kMenu);
        int16_t count = 0;
        read(rdram, menu + kCandidateCount, count);
        g_bestItem = count > 0 ? readU32(rdram, menu + kCandidates) : 0u;
        if (g_bestItem == 0u || levelTooLow(rdram, g_bestItem, g_chara))
        {
            ++g_slot;
            nextSlot(rdram, ctx);
            return;
        }
        setReg(ctx, 4, g_chara);
        call(ctx, Step::Current, virtualFunction(rdram, g_chara, kGetEquipped[g_slot]));
        return;
    }
    case Step::Current:
        if (v0 != 0u && strength(rdram, g_bestItem) <= strength(rdram, v0))
        {
            ++g_slot;
            nextSlot(rdram, ctx);
            return;
        }
        setReg(ctx, 4, g_chara);
        setReg(ctx, 5, g_bestItem);
        call(ctx, Step::Equip, virtualFunction(rdram, g_chara, kSetEquipped[g_slot]));
        return;
    case Step::Equip:
    {
        g_changed = true;
        uint16_t widget = 0u;
        read(rdram, kSlotWidgets + static_cast<uint32_t>(g_slot) * 2u, widget);
        setReg(ctx, 4, readU32(rdram, kMenu));
        setReg(ctx, 5, g_index);
        setReg(ctx, 6, widget);
        setReg(ctx, 7, static_cast<uint32_t>(g_slot));
        call(ctx, Step::Icon, kSetPartyEquipIcon);
        return;
    }
    case Step::Icon:
    {
        uint16_t widget = 0u;
        read(rdram, kSlotWidgets + static_cast<uint32_t>(g_slot) * 2u, widget);
        setReg(ctx, 4, readU32(rdram, kMenuLayout));
        setReg(ctx, 5, widget);
        setReg(ctx, 6, 1u);
        setReg(ctx, 7, 1u);
        call(ctx, Step::Visible, kSetWidgetsVisible);
        return;
    }
    case Step::Visible:
        ++g_slot;
        nextSlot(rdram, ctx);
        return;
    case Step::Stats:
        setReg(ctx, 4, readU32(rdram, kMenu));
        setReg(ctx, 5, 0xDBu);
        setReg(ctx, 6, g_index);
        call(ctx, Step::Layout, kCharaIconsLayout);
        return;
    case Step::Layout:
        setReg(ctx, 4, readU32(rdram, kNoticeSound));
        setReg(ctx, 5, 9u);
        setReg(ctx, 6, 0u);
        ctx->f[12] = 1.0f;
        call(ctx, Step::Sound, kSoundPlay);
        return;
    case Step::Sound:
        setReg(ctx, 4, readU32(rdram, kMenuLayout));
        setReg(ctx, 5, kNoticeWidget);
        setReg(ctx, 6, g_textChanged);
        setReg(ctx, 7, 0u);
        call(ctx, Step::Text, kUiSetTextString);
        return;
    case Step::Text:
        write<uint16_t>(rdram, kNoticeReturnState, static_cast<uint16_t>(kStateSlots));
        write<uint16_t>(rdram, kNoticeMode, 0u);
        setReg(ctx, 4, readU32(rdram, kMenuStates));
        setReg(ctx, 5, kStateNotice);
        setReg(ctx, 6, 0u);
        call(ctx, Step::Done, kStateMachineSetState);
        return;
    case Step::Switched:
        g_step = Step::Idle;
        setReg(ctx, 4, g_savedState);
        setReg(ctx, 5, 1u);
        setReg(ctx, 31, g_savedRa);
        g_slotSelect(rdram, ctx, runtime);
        return;
    case Step::Done:
        g_step = Step::Idle;
        setReg(ctx, 31, g_savedRa);
        setReturnS32(ctx, 1);
        ctx->pc = g_savedRa;
        return;
    }
}

// ---- The Items screen: several items at once ----
//
// Square marks the item under the cursor (it bobs); marks last across the pages.
// Cross on a bag page puts the marked items there, each whole stack in the next free
// space. R2 sends them to the transporter's storage, or with none marked on the
// overflow's page, everything there. Each is one InvMoveItemMaybe, as the game's own
// move makes, so what it won't allow stays where it is, and a notice gives the count.

int32_t readS32(const uint8_t *rdram, uint32_t address)
{
    int32_t value = 0;
    read(rdram, address, value);
    return value;
}

struct PoolView
{
    uint32_t elements = 0u;
    uint32_t stride = 0u;
    uint32_t size = 0u;
    uint32_t used = 0u;
};

bool poolView(const uint8_t *rdram, PoolView &pool)
{
    const uint32_t address = readU32(rdram, readU32(rdram, kGameData + kGameDataParty) + kPartyPool);
    pool.elements = readU32(rdram, address + 0x8u);
    pool.stride = readU32(rdram, address + 0x10u);
    pool.size = readU32(rdram, address + 0x14u);
    pool.used = readU32(rdram, address + 0x20u);
    return address != 0u && pool.elements != 0u && pool.used != 0u;
}

// Each stack still in the pool, not set aside.
template <typename Visit>
void eachStack(const uint8_t *rdram, Visit visit)
{
    PoolView pool;
    if (!poolView(rdram, pool))
    {
        return;
    }
    for (uint32_t index = 0u; index < pool.size && index < 4096u; ++index)
    {
        const uint32_t bits = readU32(rdram, pool.used + (index >> 5u) * 4u);
        if (!(bits & (1u << (index & 31u))))
        {
            continue;
        }
        const uint32_t stack = pool.elements + pool.stride * index;
        uint8_t flags = 0u;
        read(rdram, stack + kStackFlags, flags);
        if (!(flags & kStackAside))
        {
            visit(stack);
        }
    }
}

uint64_t stackKey(const uint8_t *rdram, uint32_t stack)
{
    return (static_cast<uint64_t>(stack) << 32u) | readU32(rdram, stack + kStackData);
}

int16_t stackPlace(const uint8_t *rdram, uint32_t stack)
{
    int16_t place = -1;
    read(rdram, stack + kStackPlace, place);
    return place;
}

// The first and last places of the grid on show; false for what isn't bag or overflow.
bool shownPlaces(const uint8_t *rdram, int32_t &first, int32_t &last, bool &overflow)
{
    const uint32_t grid = readU32(rdram, g_screen->grid);
    const uint32_t mode = readU32(rdram, grid + kGridMode);
    int8_t tab = 0;
    read(rdram, grid + kGridTab, tab);
    overflow = mode == kModeOverflow;
    if (overflow)
    {
        first = readS32(rdram, kOverflowFirst);
        last = readS32(rdram, kOverflowLast);
        return true;
    }
    if (g_screen->storage && mode == kModeStorage)
    {
        first = readS32(rdram, kStorageFirst) + tab * kBagPageSlots;
        last = first + kBagPageSlots - 1;
        return first <= readS32(rdram, kStorageLast);
    }
    if (mode != kModeBag)
    {
        return false;
    }
    first = readS32(rdram, kBagFirst) + tab * kBagPageSlots;
    last = first + kBagPageSlots - 1;
    return first <= readS32(rdram, kBagLast);
}

void setCellY(uint8_t *rdram, int cell, int offset)
{
    const uint32_t widget = findItemWidget(rdram, g_screen->icons);
    const uint32_t sprites = widget != 0u ? readU32(rdram, widget + kWidgetSprites) : 0u;
    if (sprites != 0u && cell >= 0 && cell < kBagPageSlots)
    {
        write<int16_t>(rdram, sprites + static_cast<uint32_t>(cell) * kSpriteBytes + 2u,
                       static_cast<int16_t>((cell / 8) * kCellHeight - 1 + offset));
    }
}

// Marked icons bob, those on the page on show.
void bobMarks(uint8_t *rdram)
{
    int32_t first = 0, last = -1;
    bool overflow = false;
    if (!shownPlaces(rdram, first, last, overflow))
    {
        return;
    }
    ++g_bobFrame;
    const int step = (g_bobFrame / 6) % 8;
    const int offset = (step < 4 ? step : 8 - step) - 2;
    for (const uint32_t stack : g_marks)
    {
        const int32_t place = stackPlace(rdram, stack);
        if (place >= first && place <= last)
        {
            setCellY(rdram, place - first, offset * 2);
        }
    }
}

void clearMarks(uint8_t *rdram)
{
    int32_t first = 0, last = -1;
    bool overflow = false;
    const bool shown = shownPlaces(rdram, first, last, overflow);
    for (const uint32_t stack : g_marks)
    {
        const int32_t place = stackPlace(rdram, stack);
        if (shown && place >= first && place <= last)
        {
            setCellY(rdram, place - first, 0);
        }
    }
    g_marks.clear();
}

void clearItemMarks(uint8_t *rdram)
{
    clearMarks(rdram);
}

// A button this screen has acted on, hidden from the game until it is let go. Taken out
// of this frame's buttons alone it would look newly pressed on every frame it is held:
// the pad's next read takes "previous" from the buttons as they were left.
uint32_t g_itemHeld = 0u;

void stripButtons(uint8_t *rdram, uint32_t mask)
{
    g_itemHeld |= mask;
    write<uint32_t>(rdram, kPad + kPadButtons, readU32(rdram, kPad + kPadButtons) & ~mask);
    write<uint32_t>(rdram, kPad + kPadPrevious, readU32(rdram, kPad + kPadPrevious) | mask);
}

// Off, and not put in "previous" by us: the pad has read since, and it was let go.
void hideHeldButtons(uint8_t *rdram)
{
    if (g_itemHeld == 0u)
    {
        return;
    }
    const uint32_t buttons = readU32(rdram, kPad + kPadButtons);
    const uint32_t previous = readU32(rdram, kPad + kPadPrevious);
    g_itemHeld &= buttons | previous;
    write<uint32_t>(rdram, kPad + kPadButtons, buttons & ~g_itemHeld);
    write<uint32_t>(rdram, kPad + kPadPrevious, previous | g_itemHeld);
}

void itemHintCells(bool marked, bool overflow)
{
    if (marked)
    {
        g_hintFirst = overflow ? kItemsMarkedOverflowFirst : kItemsMarkedFirst;
        g_hintCount = overflow ? kItemsMarkedOverflowCount : kItemsMarkedCount;
    }
    else
    {
        g_hintFirst = overflow ? kItemsOverflowFirst : kItemsFirst;
        g_hintCount = overflow ? kItemsOverflowCount : kItemsCount;
    }
}

// Where the next stack goes: with a stack of its kind with room, or a free place.
// `bagLimits`: a stack in the bag is held to its kind's own limit (a full stack of 20
// potions has no room); the storage holds 99 of anything.
int32_t nextPlace(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t moving, int32_t first,
                  int32_t last, int32_t from, bool bagLimits)
{
    std::vector<bool> taken(static_cast<size_t>(last - first + 1), false);
    uint32_t definition = 0u;
    read(rdram, moving + kStackItem, definition);
    int16_t id = -1;
    read(rdram, definition, id);
    int32_t together = -1;
    eachStack(rdram, [&](uint32_t stack) {
        const int32_t place = stackPlace(rdram, stack);
        if (stack == moving || place < first || place > last)
        {
            return;
        }
        taken[static_cast<size_t>(place - first)] = true;
        uint32_t otherDefinition = 0u;
        int16_t otherId = -2, count = 0;
        read(rdram, stack + kStackItem, otherDefinition);
        read(rdram, otherDefinition, otherId);
        read(rdram, stack + kStackCount, count);
        if (otherId != id || together >= 0 || count <= 0)
        {
            return;
        }
        const int16_t limit =
            bagLimits ? rg::menuequip::logic::stackLimit(static_cast<int32_t>(
                            rg::callGame(rdram, ctx, runtime, kStackGetMaxCount, {stack})))
                      : kStackMost;
        if (rg::menuequip::logic::stackHasRoom(count, limit))
        {
            together = place;
        }
    });
    if (together >= 0)
    {
        return together;
    }
    const int32_t span = last - first + 1;
    for (int32_t step = 0; step < span; ++step)
    {
        const int32_t place = first + (from - first + step) % span;
        if (!taken[static_cast<size_t>(place - first)])
        {
            return place;
        }
    }
    return -1;
}

void itemCall(R5900Context *ctx, ItemStep next, uint32_t function)
{
    g_itemStep = next;
    setReg(ctx, 31, kItemGridState);
    ctx->pc = function;
}

// The next stack's move, or on to redraw the page.
void nextMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    while (g_jobIndex < g_job.size())
    {
        const uint32_t stack = g_job[g_jobIndex];
        const int32_t place = g_jobToStorage
                                  ? nextPlace(rdram, ctx, runtime, stack, readS32(rdram, kStorageFirst),
                                              readS32(rdram, kStorageLast), readS32(rdram, kStorageFirst), false)
                                  : nextPlace(rdram, ctx, runtime, stack, readS32(rdram, kBagFirst),
                                              readS32(rdram, kBagLast), g_jobFrom, true);
        if (place < 0)
        {
            ++g_jobFailed;
            ++g_jobIndex;
            continue;
        }
        setReg(ctx, 4, readU32(rdram, kGameData + kGameDataParty));
        setReg(ctx, 5, stack);
        setReg(ctx, 6, static_cast<uint32_t>(place));
        ctx->r[7] = _mm_set_epi64x(0, -1);
        setReg(ctx, 8, 0u);
        setReg(ctx, 9, 0u);
        setReg(ctx, 10, 0u);
        setReg(ctx, 11, 0u);
        itemCall(ctx, ItemStep::Moved, kInvMoveItem);
        return;
    }
    clearMarks(rdram);
    setReg(ctx, 4, readU32(rdram, kMenuItemGrid));
    setReg(ctx, 5, 0x67u);
    setReg(ctx, 6, 0x76u);
    setReg(ctx, 7, 0x74u);
    setReg(ctx, 8, 0x77u);
    setReg(ctx, 9, 0x31u);
    setReg(ctx, 10, 0x30u);
    itemCall(ctx, ItemStep::Refreshed, kItemPageRefresh);
}

void startJob(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, std::vector<uint32_t> stacks, bool toStorage,
              int32_t from)
{
    g_job = std::move(stacks);
    g_jobIndex = 0u;
    g_jobMoved = 0;
    g_jobFailed = 0;
    g_jobToStorage = toStorage;
    g_jobFrom = from;
    g_savedItemRa = getRegU32(ctx, 31);
    nextMove(rdram, ctx, runtime);
}

// The screen that is up. Each starts with everything shown and nothing marked.
void useScreen(const ItemScreen &screen)
{
    if (g_screen != &screen)
    {
        g_screen = &screen;
        g_filter = 0;
        g_marks.clear();
        g_detailDef = 0xFFFFFFFFu;
        g_planUseFresh = false;
    }
}

// Item Storage's L2 and R2 alone: they stay up under the game's own windows, and with the
// option off, as its pictures of them did.
void showStorageSides(uint8_t *rdram)
{
    g_hintFirst = kStorageHints;
    g_hintCount = kStorageSideCount;
    showItemButtons(rdram, false);
}

// ---- The transporter's Item Storage: the same, on its two sides ----
//
// Square marks, on either side and across the pages; with some marked, Cross puts them where
// the cursor is, on the side on show, Triangle sends them to the other side (one already there
// stays), and Circle lets them go. R3 turns the filter. Select stays the game's own Arrange,
// and L2 and R2 its change of side. The moves are the Items screen's (nextPlace, InvMoveItem),
// made at once, then the message window says how many.
void moveMarked(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, bool toStorage, int32_t from)
{
    const int32_t first = readS32(rdram, toStorage ? kStorageFirst : kBagFirst);
    const int32_t last = readS32(rdram, toStorage ? kStorageLast : kBagLast);
    const bool across = from < 0;
    const std::vector<uint32_t> stacks = g_marks;
    if (across && std::all_of(stacks.begin(), stacks.end(), [&](uint32_t stack) {
            const int32_t at = stackPlace(rdram, stack);
            return at >= first && at <= last;
        }))
    {
        return; // all there already: they stay marked, for Cross
    }
    clearMarks(rdram);
    int moved = 0, failed = 0;
    for (const uint32_t stack : stacks)
    {
        const int32_t at = stackPlace(rdram, stack);
        if (across && at >= first && at <= last)
        {
            continue;
        }
        const int32_t place = nextPlace(rdram, ctx, runtime, stack, first, last, across ? first : from, !toStorage);
        const bool done = place >= 0 && rg::callGame(rdram, ctx, runtime, kInvMoveItem,
                                                     {readU32(rdram, kGameData + kGameDataParty), stack,
                                                      static_cast<uint32_t>(place), 0xFFFFFFFFu, 0u, 0u, 0u, 0u}) != 0u;
        ++(done ? moved : failed);
    }
    rg::callGame(rdram, ctx, runtime, kShowItemCounts, {readU32(rdram, g_screen->grid), 0x754Au, 0x7549u});
    char words[kItemNoticeBytes] = {};
    const int length = std::snprintf(words, sizeof(words), "Moved %d %s to %s.", moved, moved == 1 ? "item" : "items",
                                     toStorage ? "storage" : "your bag");
    if (failed > 0 && length > 0 && length < static_cast<int>(sizeof(words)))
    {
        std::snprintf(words + length, sizeof(words) - static_cast<size_t>(length), "\n%d couldn't be moved.", failed);
    }
    std::memcpy(rdram + (g_itemNotice & 0x1FFFFFFFu), words, sizeof(words));
    // The grid's state from its start draws the page again; then the message.
    g_storageNoticeNext = true;
    rg::callGame(rdram, ctx, runtime, kStateMachineSetState, {readU32(rdram, kStorageStates), g_screen->gridState, 0u});
}

void showStorageNotice(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t notice = findItemWidget(rdram, kStorageNoticeWidget);
    const uint32_t texts = notice != 0u ? readU32(rdram, notice + kWidgetTexts) : 0u;
    if (texts == 0u)
    {
        return;
    }
    g_storageNoticeText = readU32(rdram, texts + kTextString);
    write<uint32_t>(rdram, texts + kTextString, g_itemNotice);
    g_storageNotice = true;
    rg::callGame(rdram, ctx, runtime, kStateMachineSetState, {readU32(rdram, kStorageStates), kStorageStateNotice, 0u});
}

// a0 the state machine, a1 whether the state has just begun.
void storageGrid(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    hideHeldButtons(rdram);
    useScreen(kStorageScreen);
    int32_t first = 0, last = -1;
    bool overflow = false;
    if (!g_quickItems.load(std::memory_order_relaxed) || g_itemNotice == 0u || !shownPlaces(rdram, first, last, overflow))
    {
        hidePlanBox(rdram);
        showStorageSides(rdram);
        g_storageGrid(rdram, ctx, runtime);
        return;
    }
    const bool stored = first >= readS32(rdram, kStorageFirst) && first <= readS32(rdram, kStorageLast);
    g_hintFirst = g_marks.empty() ? kStorageHints : stored ? kStorageMarkedStorage : kStorageMarkedBag;
    g_hintCount = kStorageHintCount;
    takeDiscPlans(rdram, ctx, runtime);
    showItemHints(rdram);
    if (g_hintsShown.load(std::memory_order_relaxed) && !rg::alchemaxalmanac::visiting())
    {
        placePlanBox(rdram, ctx, runtime);
    }
    else
    {
        hidePlanBox(rdram);
    }
    g_itemHint = true;
    bobMarks(rdram);
    if (getRegU32(ctx, 5) == 0u && g_storageNoticeNext)
    {
        g_storageNoticeNext = false;
        showStorageNotice(rdram, ctx, runtime);
        setReturnS32(ctx, 1);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    if (getRegU32(ctx, 5) == 0u)
    {
        const uint32_t entry = findEntryIn(rdram, g_screen->grids, g_screen->gridTag);
        int16_t column = 0, row = 0;
        read(rdram, entry + 0x14u, column);
        read(rdram, entry + 0x16u, row);
        const int32_t cursor = first + row * 8 + column;
        if (pressed(rdram, kSquare))
        {
            stripButtons(rdram, kSquare);
            uint32_t found = 0u;
            eachStack(rdram, [&](uint32_t stack) {
                if (stackPlace(rdram, stack) == cursor)
                {
                    found = stack;
                }
            });
            const auto at = std::find(g_marks.begin(), g_marks.end(), found);
            if (at != g_marks.end())
            {
                setCellY(rdram, cursor - first, 0);
                g_marks.erase(at);
            }
            else if (found != 0u)
            {
                g_marks.push_back(found);
            }
            if (found != 0u)
            {
                rg::callGame(rdram, ctx, runtime, kPlayMenuSe, {kSoundSelect});
            }
        }
        else if (pressed(rdram, kR3))
        {
            stripButtons(rdram, kR3);
            g_filter = (g_filter + 1) % kFilterCount;
            rg::callGame(rdram, ctx, runtime, kPlayMenuSe, {kSoundSelect});
        }
        else if (!g_marks.empty() && pressed(rdram, kCircle))
        {
            stripButtons(rdram, kCircle);
            clearMarks(rdram);
        }
        else if (!g_marks.empty() && pressed(rdram, kCross | kTriangle))
        {
            const bool here = pressed(rdram, kCross);
            stripButtons(rdram, here ? kCross : kTriangle);
            moveMarked(rdram, ctx, runtime, here == stored, here ? cursor : -1);
            setReturnS32(ctx, 1);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_storageGrid(rdram, ctx, runtime);
}

// a0 the state machine, a1 whether the state has just begun.
void itemGrid(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t v0 = getRegU32(ctx, 2);
    switch (g_itemStep)
    {
    case ItemStep::Idle:
        break;
    case ItemStep::Sounded:
        g_itemStep = ItemStep::Idle;
        setReg(ctx, 4, g_savedItemState);
        setReg(ctx, 5, g_savedItemEntry);
        setReg(ctx, 31, g_savedItemRa);
        g_itemGrid(rdram, ctx, runtime);
        return;
    case ItemStep::Moved:
        if (v0 == 0u)
        {
            ++g_jobFailed;
        }
        else
        {
            ++g_jobMoved;
        }
        ++g_jobIndex;
        nextMove(rdram, ctx, runtime);
        return;
    case ItemStep::Refreshed:
    {
        char words[kItemNoticeBytes] = {};
        const char *where = g_jobToStorage ? "to storage" : "here";
        if (g_jobFailed == 0)
        {
            std::snprintf(words, sizeof(words), "Moved %d %s %s.", g_jobMoved, g_jobMoved == 1 ? "item" : "items", where);
        }
        else
        {
            std::snprintf(words, sizeof(words), "Moved %d %s %s.\n%d couldn't be moved.", g_jobMoved,
                          g_jobMoved == 1 ? "item" : "items", where, g_jobFailed);
        }
        std::memcpy(rdram + (g_itemNotice & 0x1FFFFFFFu), words, sizeof(words));
        const uint32_t notice = findWidget(rdram, kNoticeWidget);
        const uint32_t texts = notice != 0u ? readU32(rdram, notice + kWidgetTexts) : 0u;
        if (texts != 0u)
        {
            write<uint32_t>(rdram, texts + kTextString, g_itemNotice);
        }
        setReg(ctx, 4, readU32(rdram, kMenuStates));
        setReg(ctx, 5, kStateItemPopup);
        setReg(ctx, 6, 0u);
        itemCall(ctx, ItemStep::Noticed, kStateMachineSetState);
        return;
    }
    case ItemStep::Noticed:
        g_itemStep = ItemStep::Idle;
        setReg(ctx, 31, g_savedItemRa);
        setReturnS32(ctx, 1);
        ctx->pc = g_savedItemRa;
        return;
    }

    hideHeldButtons(rdram);
    uint8_t combining = 0u;
    int16_t baiting = 0;
    read(rdram, kItemCombining, combining);
    read(rdram, kItemBaiting, baiting);
    useScreen(kItemsScreen);
    int32_t first = 0, last = -1;
    bool overflow = false;
    if (!g_quickItems.load(std::memory_order_relaxed) || combining != 0u || baiting != 0 || !inMainMenu(rdram) ||
        !shownPlaces(rdram, first, last, overflow) || g_itemNotice == 0u)
    {
        g_itemGrid(rdram, ctx, runtime);
        return;
    }
    itemHintCells(!g_marks.empty(), overflow);
    if (!g_itemHint)
    {
        refreshNewItems(rdram);
    }
    takeDiscPlans(rdram, ctx, runtime);
    showItemHints(rdram);
    g_itemHint = true;
    bobMarks(rdram);
    if (getRegU32(ctx, 5) != 0u)
    {
        g_itemGrid(rdram, ctx, runtime);
        return;
    }
    const uint32_t entry = findEntry(rdram, kItemGridTag);
    int16_t column = 0, row = 0;
    read(rdram, entry + 0x14u, column);
    read(rdram, entry + 0x16u, row);
    const int32_t cursor = first + row * 8 + column;
    // Under the cursor, it has been seen.
    eachStack(rdram, [&](uint32_t stack) {
        if (stackPlace(rdram, stack) == cursor)
        {
            g_newStacks.erase(stackKey(rdram, stack));
        }
    });
    // L2 stands in for Select, which opens the game's own Arrange.
    if (pressed(rdram, kL2) && g_marks.empty() && !overflow)
    {
        stripButtons(rdram, kL2);
        write<uint32_t>(rdram, kPad + kPadButtons, readU32(rdram, kPad + kPadButtons) | kSelect);
        write<uint32_t>(rdram, kPad + kPadPrevious, readU32(rdram, kPad + kPadPrevious) & ~kSelect);
        g_itemGrid(rdram, ctx, runtime);
        return;
    }
    if (pressed(rdram, kSquare))
    {
        uint32_t found = 0u;
        eachStack(rdram, [&](uint32_t stack) {
            if (stackPlace(rdram, stack) == cursor)
            {
                found = stack;
            }
        });
        stripButtons(rdram, kSquare);
        if (found == 0u)
        {
            g_itemGrid(rdram, ctx, runtime);
            return;
        }
        const auto at = std::find(g_marks.begin(), g_marks.end(), found);
        if (at != g_marks.end())
        {
            setCellY(rdram, cursor - first, 0);
            g_marks.erase(at);
        }
        else
        {
            g_marks.push_back(found);
        }
        g_savedItemRa = getRegU32(ctx, 31);
        g_savedItemState = getRegU32(ctx, 4);
        g_savedItemEntry = getRegU32(ctx, 5);
        setReg(ctx, 4, kSoundSelect);
        itemCall(ctx, ItemStep::Sounded, kPlayMenuSe);
        return;
    }
    // R2 with nothing to send turns the filter.
    if (pressed(rdram, kR2) && g_marks.empty() && !overflow)
    {
        stripButtons(rdram, kR2);
        g_filter = (g_filter + 1) % kFilterCount;
        g_itemGrid(rdram, ctx, runtime);
        return;
    }
    if (pressed(rdram, kR2))
    {
        std::vector<uint32_t> stacks = g_marks;
        if (stacks.empty() && overflow)
        {
            eachStack(rdram, [&](uint32_t stack) {
                const int32_t place = stackPlace(rdram, stack);
                if (place >= first && place <= last)
                {
                    stacks.push_back(stack);
                }
            });
        }
        if (!stacks.empty())
        {
            startJob(rdram, ctx, runtime, std::move(stacks), true, 0);
            return;
        }
    }
    else if (!g_marks.empty() && pressed(rdram, kCross))
    {
        stripButtons(rdram, kCross);
        if (!overflow)
        {
            startJob(rdram, ctx, runtime, g_marks, false, cursor);
            return;
        }
    }
    else if (!g_marks.empty() && pressed(rdram, kCircle))
    {
        stripButtons(rdram, kCircle);
        clearMarks(rdram);
    }
    g_itemGrid(rdram, ctx, runtime);
}

uint32_t guestText(PS2Runtime &runtime, const char *text)
{
    const uint32_t size = static_cast<uint32_t>(std::strlen(text)) + 1u;
    const uint32_t address = runtime.guestCalloc(1, size);
    if (address != 0u)
    {
        std::memcpy(runtime.memory().getRDRAM() + (address & 0x1FFFFFFFu), text, size);
    }
    return address;
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_textChanged = guestText(runtime, kTextChanged);
    g_textSame = guestText(runtime, kTextSame);
    for (int index = 0; index < kHintCellCount; ++index)
    {
        g_hintStrings[index] = guestText(runtime, kHintCells[index].text);
    }
    g_hintList = runtime.guestCalloc(kAlliesCount + 1, kTextBytes);
    g_itemButtonList = runtime.guestCalloc(kMostItemHints + 2, kTextBytes);
    g_itemHintList = runtime.guestCalloc(kItemNameLines + kMostItemHints + kBagPageSlots + 4, kTextBytes);
    g_pageText = runtime.guestCalloc(1, kDetailBytes);
    g_detailText = runtime.guestCalloc(1, kDetailBytes);
    g_priceText = runtime.guestCalloc(1, kDetailBytes);
    g_planBox = runtime.guestCalloc(1, kPlanBoxBytes);
    g_planScratch = runtime.guestCalloc(1, kScratchBytes);
    loadPlanUse();
    if (!rg::overlay::hookFunction("factory", kBlueprintGridBuild, &blueprintGridBuild, g_blueprintGridBuild))
    {
        std::fprintf(stderr, "[rg] the Items screen won't say which plans use an item\n");
    }
    g_newWord = runtime.guestCalloc(1, 8u);
    if (g_newWord != 0u)
    {
        std::memcpy(runtime.memory().getRDRAM() + (g_newWord & 0x1FFFFFFFu), "New", 4u);
    }
    g_itemNotice = runtime.guestCalloc(1, kItemNoticeBytes);
    // A list of sprites ended at once (x -1): no frame.
    g_noSprites = runtime.guestCalloc(1, kSpriteBytes);
    if (g_noSprites != 0u)
    {
        write<int16_t>(runtime.memory().getRDRAM(), g_noSprites, -1);
    }
    g_textRefused = guestText(runtime, kTextRefused);
    if (const char *value = std::getenv("RG_QUICK_EQUIP"))
    {
        g_quick.store(*value != '0', std::memory_order_relaxed);
    }
    if (const char *value = std::getenv("RG_FAST_MENUS"))
    {
        g_fast.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kStateMachineSetState, &setState, g_setState) ||
        !rg::timing::hookFunction(runtime, kMenuChoiceDim, &choiceDim, g_choiceDim) ||
        !rg::timing::hookFunction(runtime, kGridCursorInput, &gridInput, g_gridInput) ||
        !rg::timing::hookFunction(runtime, kUiSetWidgetAlpha, &setAlpha, g_setAlpha) ||
        !rg::timing::hookFunction(runtime, kSetWidgetsVisible, &visibleById, g_visibleById) ||
        !rg::timing::hookFunction(runtime, kSetWidgetVisible, &visible, g_visible) ||
        !rg::timing::hookFunction(runtime, kFadeSequenceStep, &fadeSequence, g_fadeSequence) ||
        !rg::timing::hookFunction(runtime, kItemGridState, &itemGrid, g_itemGrid) ||
        !rg::timing::hookFunction(runtime, kStorageGridState, &storageGrid, g_storageGrid) ||
        !rg::timing::hookFunction(runtime, kSaveSetLastSlot, &saveSetLastSlot, g_saveSetLastSlot) ||
        !rg::timing::hookFunction(runtime, kTacticsMemberState, &tacticsMember, g_tacticsMember) ||
        !rg::timing::hookFunction(runtime, kTacticsCommandState, &tacticsCommand, g_tacticsCommand) ||
        !rg::timing::hookFunction(runtime, kTacticsAbilityState, &tacticsAbility, g_tacticsAbility) ||
        !rg::timing::hookFunction(runtime, kUiFadeWidgetAlpha, &fadeAlpha, g_fadeAlpha) ||
        !rg::timing::hookFunction(runtime, kUiFadeWidgetColor, &fadeColor, g_fadeColor) ||
        !rg::timing::hookFunction(runtime, kUiMoveWidgetUniform, &moveWidget, g_moveWidget) ||
        !rg::timing::hookFunction(runtime, kCandidatesFill, &fill, g_fill) ||
        !rg::timing::hookFunction(runtime, kItemIsEquippableBy, &equippable, g_equippable) ||
        !rg::timing::hookFunction(runtime, kSlotSelectState, &slotSelect, g_slotSelect))
    {
        std::fprintf(stderr, "[rg] the equipment screens stay the game's\n");
    }
}

PlainSpeed::PlainSpeed() { ++g_plainSpeed; }
PlainSpeed::~PlainSpeed() { --g_plainSpeed; }

void setQuickEquip(bool on)
{
    g_quick.store(on, std::memory_order_relaxed);
}

void setQuickItems(bool on)
{
    g_quickItems.store(on, std::memory_order_relaxed);
}

void setHints(bool on)
{
    g_hintsShown.store(on, std::memory_order_relaxed);
}

void setFastMenus(bool on)
{
    g_fast.store(on, std::memory_order_relaxed);
}

} // namespace rg::menuequip
