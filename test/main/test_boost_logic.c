#include "unity.h"
#include "boost_logic.h"

#include <math.h>

TEST_CASE("boost stops at cube limit", "[boost]") {
    TEST_ASSERT_TRUE(boost_temp_reached(70.1f, 60.0f, 70.0f, 80.0f));
}

TEST_CASE("boost stops at column limit", "[boost]") {
    TEST_ASSERT_TRUE(boost_temp_reached(60.0f, 80.0f, 70.0f, 80.0f));
}

TEST_CASE("boost keeps running below limits", "[boost]") {
    TEST_ASSERT_FALSE(boost_temp_reached(69.9f, 79.9f, 70.0f, 80.0f));
}

TEST_CASE("boost ignores disabled limits and lost sensors", "[boost]") {
    TEST_ASSERT_FALSE(boost_temp_reached(99.0f, 99.0f, 0.0f, 0.0f));
    TEST_ASSERT_FALSE(boost_temp_reached(NAN, NAN, 70.0f, 80.0f));
    TEST_ASSERT_FALSE(boost_temp_reached(-127.0f, 78.0f, 70.0f, 80.0f));
}
