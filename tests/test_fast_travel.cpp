// The full map with fast travel on or off (src/fast_travel_logic.h).

#include "check.h"
#include "fast_travel_logic.h"

namespace logic = rg::fasttravel::logic;

// The picker only with fast travel on, on a transporter.
TEST(fast_travel_picker_needs_option_and_transporter)
{
    CHECK(logic::pickerOpens(true, 0));
    CHECK(logic::pickerOpens(true, 12));
    CHECK(!logic::pickerOpens(true, -1));
    CHECK(!logic::pickerOpens(false, 0));
    CHECK(!logic::pickerOpens(false, -1));
}
