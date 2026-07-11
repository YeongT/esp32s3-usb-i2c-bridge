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
  한다. 현행 커널 `id_table`에는 두 쌍이 등록돼 있음:
  - `0x0403:0xc631` (FTDI — Harbaum 레퍼런스)
  - `0x1c40:0x0534` (EZPrototypes)

  둘 중 하나를 쓰되 **반드시 대상 커널 소스
  `drivers/i2c/busses/i2c-tiny-usb.c`의 `id_table`에서 확정**할 것(배포판별 상이 가능).
- 디바이스 클래스: vendor-specific. 제어전송(EP0) 기반.
- **setup 필드 엔디안**: USB 표준대로 `wValue`/`wIndex`/`wLength`는 little-endian.
  `GET_FUNC` 반환도 `__le32`(§CMD_GET_FUNC).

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

### 메시지 길이 제약

- **메시지당 최대 길이 = 255바이트.** Harbaum 레퍼런스 펌웨어의 `len`이 `uchar`라
  구조적 상한이 255. 이 펌웨어도 동일하게 255로 고정한다.
- 커널 드라이버는 명시적 per-message 상한이 없음 — 실제 한계는 **EP0 제어전송
  버퍼 크기**(TinyUSB `CFG_TUD_ENDPOINT0_SIZE` 및 vendor 제어 버퍼). 255바이트
  메시지를 한 번에 담도록 버퍼를 확보할 것.
- ⚠️ **AVR gotcha 참고**: 원조 V-USB 펌웨어는 기본 8바이트 제한이라
  `USB_CFG_LONG_TRANSFERS`를 켜야 했음. TinyUSB 이식에선 버퍼 크기만 맞추면 됨.
- **zero-length read 금지**: 현행 커널 드라이버가 `I2C_AQ_NO_ZERO_LEN_READ`
  쿼크를 선언 → `wLength`=0 읽기 요청은 오지 않음. 방어적으로 거부/무시.

## `CMD_GET_FUNC` 반환

- 레퍼런스 펌웨어와 동일하게 **`I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL`** 반환.
  - `I2C_FUNC_I2C` = `0x00000001`.
  - `I2C_FUNC_SMBUS_EMUL` = SMBus 에뮬 계열 비트 묶음 → smbus2 접근 호환성 확대.
- **`__le32`(little-endian 32bit)** 로 데이터 스테이지에 실어 반환.

## 상태 코드 (`CMD_GET_STATUS`)

| 상태 | 값 |
| ------ | ------ |
| `STATUS_IDLE` | 0 |
| `STATUS_ADDRESS_ACK` | 1 |
| `STATUS_ADDRESS_NAK` | 2 |

- 슬레이브 NAK·버스 타임아웃·arbitration-lost는 NAK/에러로 보고해 커널이
  `-ENXIO`/`-EIO`를 올리게 한다.
- **조용히 성공으로 위장 금지** — 호스트가 잘못된 0 데이터를 정상으로 오인하면 안 됨.

## 구현 참고 (ESP32-S3)

- **드롭인 ESP32-S3 i2c-tiny-usb 포트는 없음**(조사 시점). 프로토콜을 esp_tinyusb
  **vendor-specific 클래스** 위에 직접 이식한다.
- EP0 제어전송은 TinyUSB `tud_vendor_control_xfer_cb()`(3-stage: SETUP/DATA/ACK)로
  서비스한다. `bRequest`로 `CMD_*` 분기, DATA 스테이지에서 I2C 페이로드 처리.
- `CFG_TUD_ENDPOINT0_SIZE`와 vendor 제어 버퍼를 255바이트 메시지에 맞춰 설정.
- ESP-IDF I2C 마스터 드라이버(`driver/i2c_master.h`, IDF v5.x)로 실제 버스 구동.

## 검증 기준 (프로토콜 상수 출처)

두 곳이 상수·동작의 authority다. 코드와 이 문서를 여기에 동기화한다.

- 리눅스 커널 `drivers/i2c/busses/i2c-tiny-usb.c` — VID/PID `id_table`, `CMD_*`,
  `STATUS_*`, setup 필드 매핑, `I2C_AQ_NO_ZERO_LEN_READ` 쿼크.
- Harbaum `I2C-Tiny-USB/firmware` — `GET_FUNC` 값(`I2C_FUNC_I2C|I2C_FUNC_SMBUS_EMUL`),
  255바이트 메시지 상한, ACK/NAK 상태 설정, `I2C_M_RD`(0x01) 읽기/쓰기 구분.
