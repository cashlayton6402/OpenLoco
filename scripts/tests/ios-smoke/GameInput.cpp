#include "IosGameInput.h"
#include <cstdlib>
#include <iostream>

static void require(bool value, const char* message)
{
    if (!value)
    {
        std::cerr << "FAIL " << message << '\n';
        std::exit(1);
    }
}

int main()
{
    OpenLoco::Ios::TouchButton contact;
    require(contact.up() == 0, "Ignore release without a contact");
    require(contact.down(false) == 1, "Tap/build starts a left contact");
    require(contact.down(true) == 1, "Mode change/duplicate down cannot turn a held left drag into a right drag");
    require(contact.up() == 1 && !contact.pressed(), "End exactly the button that started the contact");
    require(contact.down(true) == 3, "Pan/right-click starts a right contact");
    require(contact.down(false) == 3, "Preserve right drag when native mode changes");
    require(contact.up() == 3 && contact.up() == 0, "Background/cancellation clears the held contact once");
    require(contact.down(false) == 1 && contact.up() == 1, "Fresh contact after cancellation respects the current mode");
    std::cout << "PASS touch button pairing across mode changes, cancellation and restart\n";
}
