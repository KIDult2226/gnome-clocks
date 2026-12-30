/*
 * Y900 fork: holiday calendar bindings.
 */

namespace Clocks {
namespace Utils {

[CCode (cname = "clocks_holidays_is_holiday")]
public extern bool is_statutory_holiday (int year, int month, int day);

[CCode (cname = "clocks_holidays_is_workday")]
public extern bool is_makeup_workday (int year, int month, int day);

} // namespace Utils
} // namespace Clocks
