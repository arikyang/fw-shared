# nvmcfg

- **做什麼**　具名設定值的非揮發保存：兩個槽交替寫入，寫入途中任何位元組斷電，重新上電後必為整組舊值或整組新值
- **何時用**　有少數具名的整數設定需要在斷電後保留，且要有範圍限制與預設值
- **不適合**　大量資料或日誌（用 norlog）、需要逐項獨立寫入的設定、值寬度超過 4 位元組的情況、整塊 struct（用 abstore）
- **也叫做**　settings, configuration, persistent, EEPROM, Flash, power loss, parameter storage, 參數保存, 設定保存, 斷電保護
- **依賴**　abstore, bytepack
