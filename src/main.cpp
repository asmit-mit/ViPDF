#include "app.h"
#include "utils/filesystem.h"

int main(int argc, char *argv[]) {
  ViPDF app;
  if (argc > 1)
    app.openDocument(utils::uriToPath(argv[1]));
  app.run();
  return 0;
}
