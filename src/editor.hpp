/*-------------------------------------------------------------------------------

	BARONY
	File: editor.hpp
	Desc: header file for the editor

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#pragma once

#include <vector>
#include <string>
#include <cstddef>

#include "draw.hpp"

class Stat;

static const unsigned int MAXWIDTH = 2000;
static const unsigned int MAXHEIGHT = 2000;
static const unsigned int MINWIDTH = 1;
static const unsigned int MINHEIGHT =  1;

extern std::map<int, std::string> modelFileNames;
extern int drawlayer, drawx, drawy, odrawx, odrawy;
extern int alllayers;
extern int scroll;
extern char layerstatus[20];
extern int menuVisible;
extern int subwindow;
extern int subx1, subx2, suby1, suby2;
extern char subtext[1024];
extern int toolbox;
extern int statusbar;
extern int viewsprites;
extern int showgrid;
extern int hovertext;
extern int selectedTile;
extern int tilepalette;
extern int spritepalette;
extern int mclick;
extern int selectedTool; // 0: Pencil 1: Point 2: Brush 3: Select 4: Fill
extern int allowediting; // only turned on when the mouse is over paintable screen region
extern int openwindow, savewindow, newwindow;
extern int slidery, slidersize;
extern int menuDisappear;
extern int selectedFile;
extern std::vector<std::string> mapNames;
extern std::list<std::string> modFolderNames;
extern std::string physfs_saveDirectory;
extern std::string physfs_openDirectory;
extern char filename[128];
extern char foldername[128];
extern char oldfilename[128];
extern int messagetime;
extern char widthtext[4], heighttext[4], nametext[32], authortext[32], skyboxtext[4];
extern int editproperty;
extern SDL_Cursor* cursorArrow, *cursorPencil, *cursorPoint, *cursorBrush, *cursorSelect, *cursorFill;
extern int* palette;

// button definitions
extern button_t* butX;
extern button_t* but_;
extern button_t* butTilePalette;
extern button_t* butSprite;
extern button_t* butPencil;
extern button_t* butPoint;
extern button_t* butBrush;
extern button_t* butSelect;
extern button_t* butFill;
extern button_t* butFile;
extern button_t* butNew;
extern button_t* butOpen;
extern button_t* butDir;
extern button_t* butSave;
extern button_t* butSaveAs;
extern button_t* butExit;
extern button_t* butEdit;
extern button_t* butCut;
extern button_t* butCopy;
extern button_t* butPaste;
extern button_t* butDelete;
extern button_t* butSelectAll;
extern button_t* butUndo;
extern button_t* butRedo;
extern button_t* butView;
extern button_t* butToolbox;
extern button_t* butStatusBar;
extern button_t* butAllLayers;
extern button_t* butHoverText;
extern button_t* butViewSprites;
extern button_t* butGrid;
extern button_t* butFullscreen;
extern button_t* butMap;
extern button_t* butAttributes;
extern button_t* butClearMap;
extern button_t* butDialogue;
extern button_t* butDialogueEditor;
extern button_t* butScripts;
extern button_t* butTextSourceScriptTester;
extern button_t* butHelp;
extern button_t* butAbout;
extern button_t* butEditorControls;
extern button_t* but3DMode;
extern button_t* but3DModels;

extern int menuVisible;
extern int toolbox;
extern int statusbar;
extern int viewsprites;
extern int alllayers;
extern int showgrid;
extern int hovertext;
extern int selectedTile;
extern int tilepalette;
extern int spritepalette;
extern int selectedTool;
extern bool editor3DModelsEnabled;
extern int openwindow, savewindow, newwindow;
extern int slidery;
extern int slidersize;
extern int selectedFile;
extern int messagetime;
extern char message[256];
extern Uint32 cursorflash;
extern char widthtext[4], heighttext[4], nametext[32], authortext[32], skyboxtext[4];
extern char mapflagtext[MAPFLAGTEXTS][32];
extern char spriteProperties[36][128];
extern char proceduralRoomEnabledText[4];
extern char proceduralRoomLevelsetText[PROCEDURAL_ROOM_LEVELSET_BYTES];
extern char proceduralRoomCustomCategoryText[PROCEDURAL_ROOM_CUSTOM_CATEGORY_BYTES];
extern char proceduralRoomWeightText[8];
extern int proceduralRoomCategorySelection;
extern ProceduralRoomDefinition proceduralRoomPendingDefinition;
extern bool proceduralRoomHasPendingDefinition;

void editorOpenProceduralRoomProperties();
void editorApplyProceduralRoomProperties();
void editorCancelProceduralRoomProperties();
bool editorReadProceduralRoomDefinition(
	ProceduralRoomDefinition& definition,
	char* errorText,
	std::size_t errorTextSize);
extern char tmpSpriteProperties[36][128];
static constexpr int MONSTER_PROPERTY_DISPOSITION = 32;
static constexpr int MONSTER_PROPERTY_RECRUITABLE = 33;
static constexpr int MONSTER_PROPERTY_DIALOGUE_ENABLED = 34;
static constexpr int MONSTER_PROPERTY_MINIMIMIC_APPEARANCE = 35;

/*
 * Shared monster-properties layout anchors. The inventory/equipment template
 * buttons are created in buttons.cpp while the Mini Mimic NPC row is drawn in
 * editor.cpp, so keep their vertical contract in one place. Font text is 8 px
 * high; the extra 8 px leaves a full blank row between the button and text.
 */
static constexpr int MONSTER_INVENTORY_FILE_BUTTON_Y_OFFSET = 336;
static constexpr int MONSTER_INVENTORY_FILE_BUTTON_HEIGHT = 16;
static constexpr int MINIMIMIC_NPC_CONTROLS_Y_OFFSET = 360;
static constexpr int MINIMIMIC_APPEARANCE_ROW_OFFSET = 20;
static constexpr int MINIMIMIC_DIALOGUE_LABEL_ROW_OFFSET = 40;
static constexpr int MINIMIMIC_DISPOSITION_X_OFFSET = 8;
static constexpr int MINIMIMIC_RECRUITABLE_X_OFFSET = 200;
static constexpr int MINIMIMIC_DIALOGUE_TOGGLE_X_OFFSET = 336;
static_assert(
	MINIMIMIC_NPC_CONTROLS_Y_OFFSET
		>= MONSTER_INVENTORY_FILE_BUTTON_Y_OFFSET
			+ MONSTER_INVENTORY_FILE_BUTTON_HEIGHT + 8,
	"Mini Mimic controls must not overlap monster inventory file buttons");
static_assert(
	MINIMIMIC_DIALOGUE_LABEL_ROW_OFFSET
		>= MINIMIMIC_APPEARANCE_ROW_OFFSET + 20,
	"Mini Mimic appearance and dialogue rows must not overlap");
extern int editproperty;
extern bool mode3d;
extern bool selectingspace;
extern int selectedarea_x1, selectedarea_x2;
extern int selectedarea_y1, selectedarea_y2;
extern bool selectedarea;
extern bool pasting;
extern map_t copymap;
extern list_t undolist;

/* Automatia cuboid room selection / clipboard. */
extern int roomSelectBottomLayer;
extern int roomSelectTopLayer;
extern int roomSelectStage;
extern bool roomClipboardReady;
extern int roomClipboardWidth;
extern int roomClipboardHeight;
extern int roomClipboardDepth;
extern int roomClipboardEntityCount;

void editorRoomCopySelection();
void editorRoomBeginPaste();
void editorRoomDeleteSelection();
void editorRoomPlaceClipboard(int destinationX, int destinationY, int destinationBottomLayer);
void editorRoomCancelPaste();
void roomSelectResetSelection();

// fps
extern bool showfps;
extern real_t t, ot, frameval[AVERAGEFRAMES];
extern Uint32 cycles, pingtime;
extern Uint32 timesync;
extern real_t fps;

extern Sint32 ocamx, ocamy;

// undo/redo funcs
void makeUndo();
void clearUndos();
void undo();
void redo();

// function prototypes for buttons.c:
void buttonExit(button_t* my);
void buttonExitConfirm(button_t* my);
void buttonIconify(button_t* my);
void buttonTilePalette(button_t* my);
void buttonSprite(button_t* my);
void buttonPencil(button_t* my);
void buttonPoint(button_t* my);
void buttonBrush(button_t* my);
void buttonSelect(button_t* my);
void buttonFill(button_t* my);
void buttonFile(button_t* my);
void buttonNewConfirm(button_t* my);
void buttonNew(button_t* my);
void buttonOpenConfirm(button_t* my);
void buttonOpen(button_t* my);
void buttonSaveConfirm(button_t* my);
void buttonSave(button_t* my);
void buttonSaveAs(button_t* my);
void buttonExit(button_t* my);
void buttonEdit(button_t* my);
void buttonCut(button_t* my);
void buttonCopy(button_t* my);
void buttonPaste(button_t* my);
void buttonDelete(button_t* my);
void buttonCycleSprites(button_t* my);
void buttonSelectAll(button_t* my);
void buttonUndo(button_t* my);
void buttonRedo(button_t* my);
void buttonView(button_t* my);
void buttonToolbox(button_t* my);
void buttonStatusBar(button_t* my);
void buttonAllLayers(button_t* my);
void buttonViewSprites(button_t* my);
void buttonGrid(button_t* my);
void button3DMode(button_t* my);
void button3DModels(button_t* my);
void buttonHoverText(button_t* my);
void buttonMap(button_t* my);
void buttonAttributes(button_t* my);
void buttonAttributesConfirm(button_t* my);
void buttonProceduralRoomProperties(button_t* my);
void buttonClearMap(button_t* my);
void buttonClearMapConfirm(button_t* my);
void buttonDialogue(button_t* my);
void buttonDialogueEditor(button_t* my);
void openQuestDialogueEditor();
void buttonScripts(button_t* my);
void buttonHelp(button_t* my);
void buttonAbout(button_t* my);
void buttonEditorToolsHelp(button_t* my);
void buttonEditorControls(button_t* my);
void buttonCloseSubwindow(button_t* my);
void buttonSpriteProperties(button_t* my);
void buttonSpritePropertiesConfirm(button_t* my);
void buttonCloseSpriteSubwindow(button_t* my);
void buttonMonsterItems(button_t* my);
void buttonMonsterInventoryPrevPage(button_t* my);
void buttonMonsterInventoryNextPage(button_t* my);
void buttonMonsterInventoryAddSlot(button_t* my);
void buttonMonsterInventoryRemoveSlot(button_t* my);
void buttonMonsterInventorySaveTemplateFile(button_t* my);
void buttonMonsterInventoryLoadTemplateFile(button_t* my);
void buttonMonsterEquipmentSaveTemplateFile(button_t* my);
void buttonMonsterEquipmentLoadTemplateFile(button_t* my);
void drawMonsterTemplateBrowser();
bool editorDescribeSAMItem(Sint32 runtimeID, const char* stableID,
    char* nameOut, size_t nameOutSize, char* detailOut, size_t detailOutSize);
const char* editorGetMonsterSlotStableID(Stat* stats, int itemSlot);
const char* editorGetSAMItemStableIDForEditorValue(Sint32 editorItemValue);
Sint32 editorResolveSAMItemStableIDToEditorValue(
    const char* stableID, Sint32 fallbackEditorValue);
bool editorSAMItemPropertyValueIsValid(
    Sint32 propertyValue, Sint32 previousEditorValue, const char* stableID);
bool editorSAMItemStableIDIsAvailable(const char* stableID);
int editorSAMItemCatalogCount();
const char* editorSAMItemCatalogStableIDAt(int index);
const char* editorSAMItemCatalogNameAt(int index);
void buttonMonsterEffectsOpen(button_t* my);
void buttonMonsterEffectsDone(button_t* my);
void buttonMonsterEffectsAdd(button_t* my);
void buttonMonsterEffectsRemove(button_t* my);
void buttonMonsterEffectsCycle(button_t* my);
void buttonMonsterEffectsStrengthDown(button_t* my);
void buttonMonsterEffectsStrengthUp(button_t* my);
void buttonMonsterEffectsDurationDown(button_t* my);
void buttonMonsterEffectsDurationUp(button_t* my);
void buttonMonsterEffectsPermanent(button_t* my);
void buttonMonsterEffectsToggleAll(button_t* my);
extern int monsterInventoryPage;
extern bool monsterEffectsShowAll;
void monsterEffectsSetRowsVisible(bool visible);
void initMonsterPropertiesWindow();
void buttonOpenDirectory(button_t* my);
void buttonOpenPrevMap(button_t* my);
void buttonOpenNextMap(button_t* my);

extern char itemName[128];
extern int itemSelect;
extern int itemSlotSelected;
int loadItems();
void buttonStartSingleplayer(button_t* my);
void steamStatisticUpdate(int statisticNum, ESteamStatTypes type, int value);
class AchievementObserver
{
public:
	void updateGlobalStat(int index, int value); // dummy :<
	int checkUidIsFromPlayer(Uint32 uid);
	Uint32 playerUids[MAXPLAYERS] = { 0 };
};
extern AchievementObserver achievementObserver;
void propertyPageTextAndInput(int numProperties, int width);
void propertyPageError(int rowIndex, int resetValue);
void propertyPageCursorFlash(int rowSpacing);
void reselectEntityGroup(); // selects group of entities within current selection
#define TICKS_PER_SECOND 50
extern view_t camera;
