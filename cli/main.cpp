// XEM Engine command-line entry. All behavior lives in xem::runCli so the
// same code is reachable from tests and tooling.
#include "agent/Cli.h"

int main(int argc, char** argv) {
    return xem::runCli(argc, argv);
}
