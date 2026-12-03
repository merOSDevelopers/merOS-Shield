// merOS Shield Android (deneysel): henuz tasinmamis Windows'a ozgu parcalarin yer tutuculari
#include "js.h"
#include "i18n.h"
namespace mer {
namespace i18n {
std::vector<std::wstring> GetLanguageList() { return {L"tr-TR", L"tr", L"en-US", L"en"}; }
const wchar_t* GetLanguageCode() { return L"tr-TR"; }
} // namespace i18n
namespace js {
void InstallIntl(Runtime&) {}
} // namespace js
} // namespace mer
