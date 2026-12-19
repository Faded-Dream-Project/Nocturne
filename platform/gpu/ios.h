// UIKit owns the view. Metal retains its layer for the game thread.
CAMetalLayer *nc_ios_metal_layer(void);
void nc_metal_wait_idle(void);
