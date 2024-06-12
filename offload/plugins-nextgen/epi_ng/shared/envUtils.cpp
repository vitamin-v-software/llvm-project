
#include "envUtils.h"


template <int N>
static bool string_is_in_set_nocase(const char *str, const char *(&set)[N]) {
  assert(str && "Invalid string");
  return std::any_of(
      set, set + N, [&](const char *elem) { return !::strcasecmp(str, elem); });
}


bool env_var_is_true_or_set(const char *var_name, bool default_value) {
  const char *var_value = ::getenv(var_name);
  if (!var_value)
    return default_value;
  const char *set[] = {"", "1", "on", "true"};
  return string_is_in_set_nocase(var_value, set);
}
