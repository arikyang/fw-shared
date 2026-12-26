# abstore

- **做什麼**　一整塊資料的非揮發保存：兩個槽交替寫入，寫入途中斷電，仍保有完整的舊資料或新資料
- **何時用**　設定是一個 struct，或含有浮點數、字串、指標編號等 nvmcfg 放不下的內容。EEPROM 和要整頁抹除的 Flash 都可以，寫入單位是 1 或 2 位元組
- **不適合**　少數具名整數且要範圍檢查（用 nvmcfg）、日誌（用 norlog）、很頻繁的寫入（只有兩個槽，沒有平均磨損）、寫入單位 4 位元組以上的 Flash
- **也叫做**　settings struct, blob, save, persistent, EEPROM, Flash page, checksum, power loss, power cut, 整塊設定, 設定保存, 斷電保護, 雙備份
- **依賴**　crc16, bytepack

在 AVR 上約佔 1.8 KB 程式空間（grbl 實測）。空間吃緊時先算過再用。

`abstore_save` 不會發現寫入失敗。存好之後還有別的動作要靠它（例如告訴別台「我存好了」），就用 `abstore_save_checked`：它會讀回來比對，沒存進去就回報，而且舊的那份還在。

struct 的欄位一改，舊資料就對不上。欄位改變時要換 `magic`，並自己處理舊格式的搬移。
