# periodic

- **做什麼**　毫秒計時的週期事件判斷，處理 32 位元計時器溢位（header-only，static inline）
- **何時用**　需要固定週期的工作（遙測、控制迴圈），或需要從上一次實際發生時間起算的週期（取樣間隔修改後重新計時）
- **不適合**　需要精準硬體計時器、單次延遲，或需要在中斷中觸發的情況
- **也叫做**　timer, interval, tick, scheduler, wraparound, rollover, 定時, 定期, 週期, 每隔一段時間
- **依賴**　無
