#pragma once

// Shared by desktop frontends and game-specific camera hooks. Disabled by default.
void display_set_widescreen(bool enabled);
bool display_widescreen();
void display_set_output_aspect(float aspect);
float display_output_aspect();
enum class MenuFill { Blur, Stretch, Bars };
void display_set_menu_fill(MenuFill fill);
MenuFill display_menu_fill();
// The game decides when its desktop settings hint is appropriate. The frontend
// only displays the host overlay, without reading guest addresses or state.
void display_set_settings_hint(bool visible);
bool display_settings_hint();
// Nonzero logical UI width requests enough render samples for the output width.
// Zero restores the user's normal internal scale when this UI closes.
void display_set_ui_render_width(unsigned width);
unsigned display_ui_render_width();
