# USB 프로토콜 — i2c-tiny-usb 에뮬레이션 계약

| Field | Value |
| ------- | ------- |
| Type | technical-design |
| Audience | engineering |
| Status | draft |
| Source of truth | this document |
| Last reviewed | 2026-07-11 |

호스트가 **별도 드라이버 설치 없이** 인식하도록, 커널 인트리 `i2c-tiny-usb`
드라이버가 바인딩하는 장치를 그대로 흉내낸다. 모든 I2C 동작은 **EP0 제어전송**으로
수행한다(대량전송 엔드포인트 불필요).

## 열거

- **VID/PID**: 대상 커널 `i2c-tiny-usb` 드라이버의 `id_table`에 등록된 값과 일치해야
  한다. 흔히 인용되는 값은 `0x0403:0xc631`이나 **반드시 대상 커널 소스
  `drivers/i2c/busses/i2c-tiny-usb.c`에서 검증**할 것.
- 디바이스 클래스: vendor-specific. 제어전송(EP0) 기반.

## 제어전송 명령 (bRequest)

| 명령 | 값 | 동작 |
| ------ | ------ | ------ |
| `CMD_ECHO` | 0 | `wValue` 그대로 반향 — 링크 확인 |
| `CMD_GET_FUNC` | 1 | 지원 기능 비트마스크(32bit) 반환 |
| `CMD_SET_DELAY` | 2 | 비트뱅 딜레이 설정 — HW I2C면 무시/근사 |
| `CMD_GET_STATUS` | 3 | 직전 트랜잭션 상태 반환 |
| `CMD_I2C_IO` | 4 | 실제 I2C 전송. `\|BEGIN(1)`·`\|END(2)` 플래그로 START/STOP 제어 |

## `CMD_I2C_IO` 필드 매핑

- `bRequest` = `CMD_I2C_IO` (+ `BEGIN`/`END` 플래그) — START/STOP 발행 여부.
- `wValue` = 메시지 플래그. **`I2C_M_RD`(0x01)** 이면 읽기, 없으면 쓰기.
- `wIndex` = 7비트 슬레이브 주소.
- `wLength` = 데이터 길이. 데이터 스테이지가 페이로드
  (쓰기=host→device, 읽기=device→host).

### 조합 트랜잭션 (write-then-read) — 필수

레지스터 읽기는 다음 형태다. 지원해야 한다.

```text
1) 레지스터 주소 쓰기   : BEGIN, STOP 없음   (wValue=쓰기, wLength=1)
2) repeated START
3) N바이트 읽기         : END               (wValue=I2C_M_RD, wLength=N)
```

- **버스트 읽기**: N>1 읽기를 한 트랜잭션으로 처리(슬레이브 레지스터 자동 증가).

## `CMD_GET_FUNC` 반환

- 최소 `I2C_FUNC_I2C`(0x00000001).
- SMBus 에뮬 비트(`I2C_FUNC_SMBUS_EMUL`)를 함께 보고하면 smbus2 계열 접근과
  호환성이 넓어진다.

## 상태 코드 (`CMD_GET_STATUS`)

| 상태 | 값 |
| ------ | ------ |
| `STATUS_IDLE` | 0 |
| `STATUS_ADDRESS_ACK` | 1 |
| `STATUS_ADDRESS_NAK` | 2 |

- 슬레이브 NAK·버스 타임아웃·arbitration-lost는 NAK/에러로 보고해 커널이
  `-ENXIO`/`-EIO`를 올리게 한다.
- **조용히 성공으로 위장 금지** — 호스트가 잘못된 0 데이터를 정상으로 오인하면 안 됨.

## 검증 기준

리눅스 커널 `drivers/i2c/busses/i2c-tiny-usb.c` — VID/PID·프로토콜의 유일한 검증 출처.
값·상수는 여기서 확인하고 코드와 이 문서를 동기화한다.
