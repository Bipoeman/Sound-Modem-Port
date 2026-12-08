// The application's real main(), renamed so the GUI test can start the app
// exactly as a user would and then drive it from inside its event loop.
#define main smp_app_main
#include "main.cpp"
