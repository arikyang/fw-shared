# rto

- **做什麼**　重送前要等多久：跟著實際來回時間調整，有上下限（header-only，static inline）
- **何時用**　要等對方確認才停止重送，而來回時間會變，例如多跳轉送、補送大量積壓、共用頻寬。固定的等待時間在變慢時會一直白送，讓網路更慢
- **不適合**　來回時間固定的點對點連線（arq 的固定逾時就夠）、需要逐次加倍退避的情況
- **也叫做**　RTT, RTO, round trip time, retransmission timeout, adaptive timeout, smoothing, 來回時間, 逾時時間, 重送間隔, 自適應
- **依賴**　無
