# norlog

- **做什麼**　NOR Flash 上的環形日誌：固定長度的紀錄依序號寫入，可以不照順序移除，任何一步斷電都不掉已收下的資料
- **何時用**　資料要先存著，等對方確認後才丟，例如斷線時累積量測值，恢復後補送。外接 SPI NOR、4 KB 的 sector、能逐 byte 寫入
- **不適合**　設定（用 nvmcfg、abstore）、長度不固定的紀錄、滿了要覆蓋最舊的（這裡會拒收）、不能逐 byte 寫入的晶片內建 Flash、很短的紀錄（每個 sector 最多 24 筆，16 byte 的只用到一成空間，約 160 byte 最省）
- **也叫做**　log, journal, ring buffer, circular log, store and forward, SPI NOR, data logger, power loss, wear leveling, 日誌, 環形緩衝, 斷電保護, 暫存, 斷線續傳, 磨損平均
- **依賴**　crc16, bytepack

每個 sector 用 12 byte RAM。開機會掃描全部 sector，容量大時要先量開機時間。

踩過的坑，都有測試擋著（`tests/` 裡同名的 `.patch` 會把錯誤放回去）：

- 正在寫的 sector 也要能回收。跳過它的話，接近滿載時連續斷電會卡死。含最新那筆的不能回收，裡面寫壞的格子要等別的 sector 空出來才收得回。
- 寫入回報失敗，資料可能其實寫進去了。那格要作廢，否則重開後會冒出一筆「沒收下」的資料，和重寫的同號。
- 搬到一半讀取失敗，不能當成那筆不存在。
- 搬移後要讀回比對才能作廢舊的，驅動程式回報成功不夠。
- 一個 sector 永久壞掉，不能每次都再選到它，整個停住。要避開它繼續存；留給搬移用的最後一個空 sector，要用之前先試過。
- 收下之後才壞掉的紀錄，要說得出來並讓出空間。讀一次錯不算，連讀幾次都錯才放棄。

產品要定期呼叫 `norlog_scrub`，並在 `norlog_lost` 或 `norlog_bad` 不是 0 時通知人換零件。

`tests/nor_sim.h` 是假的 NOR，可以在任何寫入、抹除途中斷電，也可以回報失敗。其他要存 Flash 的程式也能拿去測。
測試只在電腦上跑，真的 SPI NOR 和真的斷電還沒測（`PENDING_HIL`）。
