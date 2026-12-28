/* The Training Lab's two buttons on its select, Import over Hazards, in the middle between its narrower doors
 * (game/include/mu_press_start.inc), where TM-CE has them. The Lab draws them (src/lab_css.c); the select asks about
 * them (shim/mu_tmce_event.c), as an A there is theirs alone. */
#ifndef MU_LAB_BUTTONS_H
#define MU_LAB_BUTTONS_H

#define LAB_BUTTON_X 0.0f
#define LAB_IMPORT_Y (-7.0f)
#define LAB_HAZARDS_Y (-13.0f)
#define LAB_BUTTON_W 5.3f     /* half of its width and height */
#define LAB_BUTTON_H 2.5f

/* Is a hand on one of them? x and y are its place as the select keeps it; its finger is 5 right and 1 down of that. */
static inline int mu_lab_on_button(float x, float y)
{
    x += 5;
    y -= 1;
    return x > LAB_BUTTON_X - LAB_BUTTON_W && x < LAB_BUTTON_X + LAB_BUTTON_W &&
           ((y > LAB_IMPORT_Y - LAB_BUTTON_H && y < LAB_IMPORT_Y + LAB_BUTTON_H) ||
            (y > LAB_HAZARDS_Y - LAB_BUTTON_H && y < LAB_HAZARDS_Y + LAB_BUTTON_H));
}

#endif
