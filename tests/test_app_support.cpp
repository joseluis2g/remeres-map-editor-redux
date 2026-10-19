// Gives the persistence test the application symbols that the editor's object
// library references (wxGetApp() and Application::Unload()). Compiling the real
// application.cpp keeps those definitions identical to the editor; its entry
// point is renamed so the test executable keeps its own main().
#define main rme_application_main
#include "app/application.cpp"
#undef main
