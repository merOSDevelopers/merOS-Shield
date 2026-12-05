// merOS Shield - surum ve guncelleme kaynagi
#pragma once

namespace mer {

// Bu derlemenin surumu (GitHub Releases etiketi ile karsilastirilir: "v6.4.0" ya da "6.4.0")
constexpr const wchar_t* kAppVersion = L"6.4.0";

// Guncellemelerin alinacagi GitHub deposu ("sahip/depo"). Kendi deponu yaz.
// Derlemeden degistirmek icin exe'nin yanina merOS_guncelleme.txt koy (ilk satir: sahip/depo).
// Surumde (Release) "merOSShield.exe" adli bir dosya (asset) bulunmali.
constexpr const wchar_t* kUpdateRepo = L"merOSDevelopers/merOS-Shield";

} // namespace mer
