# chanmap

- **做什麼**　避開受干擾的 BLE 頻道：統計每個 data channel 的成敗，停用比別人差很多的，過一陣子再放回來試
- **何時用**　BLE 的 central，旁邊有 Wi-Fi 等 2.4 GHz 設備，而且控制器能回報每個連線事件用了哪個頻道、有沒有收到
- **不適合**　peripheral（頻道由 central 決定）；廣播的三個頻道；控制器已經自己避開；整個頻段都被蓋住（沒有好頻道可換，靠重送）
- **也叫做**　AFH, adaptive frequency hopping, channel map, channel classification, Wi-Fi coexistence, 跳頻, 干擾, 頻道表
- **依賴**　periodic

控制器怎麼回報、怎麼設定由呼叫端接，例如 SoftDevice Controller 的 QoS connection event report 和 HCI 的 LE Set Host Channel Classification。新的頻道表要過幾個連線事件才生效，中間仍會收到舊頻道的結果。預設門檻只在模擬中試過。
