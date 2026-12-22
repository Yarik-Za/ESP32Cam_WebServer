#include "unity.h"
#include "input_validation.h"

void test_parse_positive_integer()
{
    int result = 0;
    TEST_ASSERT_TRUE(InputValidation::parseInteger("123", result));
    TEST_ASSERT_EQUAL_INT(123, result);
}

void test_parse_zero()
{
    int result = -1;
    TEST_ASSERT_TRUE(InputValidation::parseInteger("0", result));
    TEST_ASSERT_EQUAL_INT(0, result);
}

void test_parse_negative_integer()
{
    int result = 0;
    TEST_ASSERT_TRUE(InputValidation::parseInteger("-42", result));
    TEST_ASSERT_EQUAL_INT(-42, result);
}

void test_reject_empty_string()
{
    int result = 10;
    TEST_ASSERT_FALSE(InputValidation::parseInteger("", result));
}

void test_reject_null_pointer()
{
    int result = 10;
    TEST_ASSERT_FALSE(InputValidation::parseInteger(nullptr, result));
}

void test_reject_non_numeric_characters()
{
    int result = 10;
    TEST_ASSERT_FALSE(InputValidation::parseInteger("12abc", result));
    TEST_ASSERT_FALSE(InputValidation::parseInteger("1.5", result));
    TEST_ASSERT_FALSE(InputValidation::parseInteger("--5", result));
}

void test_reject_integer_overflow()
{
    int result = 10;
    TEST_ASSERT_FALSE(
        InputValidation::parseInteger("999999999999999999999999", result));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_parse_positive_integer);
    RUN_TEST(test_parse_zero);
    RUN_TEST(test_parse_negative_integer);
    RUN_TEST(test_reject_empty_string);
    RUN_TEST(test_reject_null_pointer);
    RUN_TEST(test_reject_non_numeric_characters);
    RUN_TEST(test_reject_integer_overflow);
    return UNITY_END();
}
