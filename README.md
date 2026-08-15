# 自主月結時間帳戶制試算器（純 C11 單檔版）

這是 Python v2 試算器的純 C11 版本。程式本體只有一個 `.c` 檔，不需要
cJSON 或其他第三方函式庫；下載後可直接編譯成 Windows、Linux 或 macOS
命令列程式。

> 本程式用於制度規劃與試算，不構成台灣勞動法合規判定。

## 核心公式

```text
Q = [(D - S) × 8] - (H × 8)
R = S + H
1R = 連續 24 小時完整休息權
```

- `D`：當月總日數
- `S`：當月星期六、星期日總數
- `H`：當月國定假日數
- 國定假日即使落在六日，仍個別使基本工時減少 8 小時並增加 1R

## 功能

- 任意年份的年度／月度工時試算
- 國定假日帳
- 每日工作紀錄；禁止單筆跨日、跨月
- 基本工時完成後自動鎖定；額外工時必須先有公司授權
- 請假按 5 分鐘向上取整，並分別記錄工時與薪資效果
- 公司預先指定出勤
- 加班費／補休分帳
- 連續 24 小時完整休息權紀錄
- 月底關帳及季末考核旗標
- Windows UTF-8 主控台、離開停留及錯誤紀錄

## 編譯

GCC：

```sh
gcc -std=c11 -Wall -Wextra -Wpedantic -O2 \
  autonomous_monthly_time_account.c -o autonomous_time_account
```

Clang：

```sh
clang -std=c11 -Wall -Wextra -Wpedantic -O2 \
  autonomous_monthly_time_account.c -o autonomous_time_account
```

MSVC Developer Command Prompt：

```bat
cl /nologo /std:c11 /W4 /utf-8 /O2 autonomous_monthly_time_account.c
```

## 執行

Windows 可以雙擊 `autonomous_time_account.exe`，或在命令列執行：

```sh
./autonomous_time_account
```

第一次執行時，程式會在執行檔所在目錄建立：

```text
time_account_data.json
```

資料採 UTF-8 JSON，主要欄位與 Python v2 相容。請勿在程式開啟時手動修改；
建議定期備份。若 JSON 外層已損壞，程式會先嘗試改名保存，再建立空白帳本。

## 單檔版限制

- 每一種紀錄最多 1,024 筆；達到上限時程式會拒絕新增，不會覆蓋舊資料。
- 這是針對既定資料結構的輕量 JSON 讀寫器，不是通用 JSON 函式庫。
- 未定案規則（例如補休如何消耗、不同假別是否抵充基本工時）仍由使用者逐筆指定，程式不擅自定案。

## 自動建置

GitHub Actions 會在 Ubuntu 使用 GCC、在 Windows 使用 MSVC 編譯並執行啟動
煙霧測試；Windows 成品會以 workflow artifact 提供下載。
