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
| `CMD_ECHO` | 0 | `wValue` 2바이트 LE 반향. 커널은 안 보냄(테스트용) |
| `CMD_GET_FUNC` | 1 | 지원 기능 비트마스크(`__le32`) 반환 |
| `CMD_SET_DELAY` | 2 | 커널 probe 시 1회 전송(wLength=0). **반드시 ACK — stall 시 probe가 -EIO로 실패**. wValue=비트 딜레이(us), 주파수 ≈ 1e6/wValue Hz로 근사 또는 무시 |
| `CMD_GET_STATUS` | 3 | 직전 트랜잭션 상태 1바이트 반환. **커널이 매 메시지 후 읽음** |
| `CMD_I2C_IO` | 4 | 실제 I2C 전송. `\|BEGIN(1)`·`\|END(2)` 플래그로 START/STOP 제어 |

커널 `usb_xfer()`의 플래그 조합: 단일 메시지 전송 → bRequest **7**(4\|1\|2), 다중
메시지의 첫 번째 → **5**, 마지막 → **6**, 중간 → **4**(bare). `I2C_RDWR` ioctl은
최대 42개 메시지를 허용하므로 중간 메시지(4)와 **write+write 시퀀스도 실제로
발생**한다(EEPROM 툴 등).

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
  구조적 상한이 255. 이 펌웨어도 동일 — 초과 요청은 SETUP에서 stall.
- 커널 드라이버 자체는 명시적 per-message 상한이 없음. 전송은 usbd_control이
  EP0에서 64B씩 청크로 나름 — 애플리케이션은 wLength 크기의 **static 스테이징
  버퍼**만 확보하면 됨.
- ⚠️ **AVR gotcha 참고**: 원조 V-USB 펌웨어는 기본 8바이트 제한이라
  `USB_CFG_LONG_TRANSFERS`를 켜야 했음. TinyUSB 이식엔 해당 없음.
- **zero-length read 금지**: 현행 커널 드라이버가 `I2C_AQ_NO_ZERO_LEN_READ`
  쿼크를 선언 → `wLength`=0 읽기는 커널에서 안 옴(quick-read 불가). raw libusb
  호스트 대비 방어적으로 probe로 처리.
- **zero-length write는 필수 지원**: `i2cdetect` 기본 스캔(SMBus quick write)이
  이것. 대부분 주소 범위에서 사용.

## `CMD_GET_FUNC` 반환

- **`0x0EFF0009`** = `I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL` (현행 linux
  `include/uapi/linux/i2c.h` 기준 산출). 레퍼런스 펌웨어는 2007년 헤더 기준
  `0x8EFF0001`을 보고하나 커널·툴은 개별 비트만 검사하므로 둘 다 호환.
- **광고 금지 비트**: `I2C_FUNC_SMBUS_READ_BLOCK_DATA`(`I2C_M_RECV_LEN` 필요),
  `10BIT_ADDR`, `PROTOCOL_MANGLING`, `NOSTART` — 미구현 기능을 광고하면 커널이
  해당 경로를 시도하다 깨진다.
- **`__le32`(little-endian 32bit)** 로 데이터 스테이지에 실어 반환.

## 상태 코드 (`CMD_GET_STATUS`)

| 상태 | 값 |
| ------ | ------ |
| `STATUS_IDLE` | 0 |
| `STATUS_ADDRESS_ACK` | 1 |
| `STATUS_ADDRESS_NAK` | 2 |

- 슬레이브 NAK·버스 타임아웃·arbitration-lost는 NAK로 보고해 커널이
  `-ENXIO`를 올리게 한다.
- **조용히 성공으로 위장 금지** — 호스트가 잘못된 0 데이터를 정상으로 오인하면 안 됨.

### 읽기 NAK의 정확한 처리 (클론들이 흔히 틀리는 지점)

주소 NAK가 난 **읽기**라도 EP0 IN 데이터 스테이지를 **wLength 만큼 0x00으로 채워
정상 완료**시키고, NAK는 오직 `CMD_GET_STATUS`로 보고한다. 커널 errno 매핑:

| 펌웨어 동작 | 커널 결과 |
| ------ | ------ |
| wLength 채움 + status NAK (**정답**, harbaum 동일) | `-ENXIO` (device not present) |
| short/ZLP 응답 (i2c-star 버그) | `-EIO` + dmesg 스팸 |
| EP0 stall (dquadros 버그) | `-EIO` + dmesg 스팸 |

`i2cdetect`가 0x30-0x37/0x50-0x5F 범위를 read로 스캔하므로 이 구분이 실사용에서
바로 드러난다.

### 트랜잭션 실행 모델 (본 펌웨어)

ESP-IDF `i2c_master`는 트랜잭션 원자적(START..STOP)이라 "STOP 없는 write"를 바로
쏠 수 없다. 대응: **지연 실행** — `END` 없는 write 세그먼트는 버퍼에 누적하고,
닫는 세그먼트 도착 시 한 번에 실행한다.

| 시퀀스 | 실행 |
| ------ | ------ |
| write(BEGIN\|END), len=0 | `i2c_master_probe` (SMBus quick, i2cdetect 기본 스캔) |
| write(BEGIN\|END), len>0 | `i2c_master_transmit` |
| read(BEGIN\|END) | `i2c_master_receive` |
| write(no END, len>0) → read(END) | `i2c_master_transmit_receive` — repeated START 보장 |
| write(no END) → write(END) | **미지원 → status NAK.** 레퍼런스는 메시지마다 Sr+주소 재발행 — 연결 실행하면 레지스터 포인터 장치에서 무성 손상. 위장 대신 정직한 NAK |
| zero-length write(no END) | 미지원 → NAK (`transmit_receive`가 write_size=0 불가) |
| 다중 no-STOP write 세그먼트 | 미지원 → NAK (동일 Sr 재현 불가) |
| 주소 변경 without STOP / read without STOP | 미지원 → status NAK |

- pend는 **최대 1개 세그먼트**(write-then-read의 write 절반)만 보관.
- **read가 BEGIN을 달고 오면 새 커널 트랜잭션** — 이전 트랜잭션이 중단되어 남은
  pending은 stale이므로 폐기(병합 시 무성 오염).
- 지연된 write의 GET_STATUS는 낙관적 ACK — 실제 NAK는 트랜잭션을 닫는 세그먼트의
  status에서 드러나고, 커널은 매 메시지 status를 검사하므로 전체 전송의 errno는
  동일하다.
- SMBus 에뮬 경로(i2cget/i2cset/i2cdetect/블록 IO)는 전부 지원 표 위쪽 4행에
  해당 — 미지원 시퀀스는 raw `I2C_RDWR` ioctl로만 만들 수 있는 형태다. 필요해지면
  IDF v5.4+ `i2c_master_execute_defined_operations`로 임의 시퀀스 지원 가능(향후).

## 구현 참고 (ESP32-S3)

- **드롭인 ESP32-S3 i2c-tiny-usb 포트는 없음**(조사 시점 — 본 펌웨어가 최초).
  가장 가까운 아키텍처 선례: Nicolai-Electronics/rp2040-i2c-interface (RP2040+TinyUSB).
- **vendor 라우팅 안전 근거**: TinyUSB v0.19 `usbd.c process_control_request()`는
  vendor-TYPE 요청을 recipient 스위치 **이전에** `tud_vendor_control_xfer_cb`로
  보낸다. 커널이 `USB_RECIP_INTERFACE` + wIndex=슬레이브주소로 보내도 인터페이스
  번호 라우팅에 걸리지 않는다.
- **0-엔드포인트 vendor 인터페이스**: v0.19 `vendord_open()`은 EP 없는 vendor
  인터페이스를 정상 claim(원조 AVR 디스크립터와 동일 레이아웃). 단
  `CONFIG_TINYUSB_VENDOR_COUNT=1` 필수 — 미클레임 인터페이스는 SET_CONFIGURATION
  실패. bulk FIFO는 `RX/TX_BUFSIZE=0`으로 비활성.
- **IAD 금지 조건**: 커널 probe는 vendor 인터페이스가 `bFunctionClass != 0xFF`인
  IAD에 속하면 `-ENODEV`. 컴포지트 구성 금지(스펙 §7)와 일치.
- EP0 멀티패킷: 255바이트 페이로드는 usbd_control이 64B씩 나눠 나른다. SETUP에서
  넘긴 버퍼 포인터가 비동기로 쓰이므로 **static 버퍼 필수**.
- ESP-IDF I2C 마스터(`driver/i2c_master.h`, **v5.2 이상**)로 버스 구동.
  NAK 에러코드: v5.x `ESP_ERR_INVALID_STATE`, v6+ `ESP_ERR_INVALID_RESPONSE` —
  둘 다 처리. zero-length 전송은 `i2c_master_probe`만 가능.

## WCID (MS OS 2.0) — Windows 전용 편의 기능

`CONFIG_BRIDGE_USB_WCID`(기본 on)를 켜면 Windows가 이 장치에 **WinUSB를 자동
바인딩**한다. Zadig로 손수 드라이버를 물릴 필요가 없어져 libusb/pyusb 호스트
(`tools/bridge_smoketest.py`)가 꽂자마자 동작한다. **리눅스에는 아무 영향이 없다** —
커널은 VID/PID로 붙고 이 디스크립터를 요청하지도 않는다.

구성 요소 (`main/usb/usb_wcid.c`):

- **BOS 디스크립터** — MS OS 2.0 platform capability. 호스트는 `bcdUSB >= 0x0201`
  일 때만 BOS를 요청하므로, WCID가 켜지면 `bcdUSB`가 `0x0200` → `0x0201`로 올라간다.
- **MS OS 2.0 디스크립터 세트** — set header → configuration subset → function
  subset → { compatible ID `WINUSB`, registry property `DeviceInterfaceGUIDs` }.
- **vendor 요청** `bRequest = CONFIG_BRIDGE_USB_WCID_VENDOR_CODE`(기본 32),
  `wIndex = 7`로 세트를 반환.

⚠️ **vendor code는 반드시 `CMD_*` 범위(0..7) 밖이어야 한다.** 안 그러면 프로토콜
명령을 가려버린다. Kconfig가 `range 8 255`로 강제하고, `usb_wcid.c`의
`_Static_assert`가 빌드 타임에 한 번 더 막는다.

## 확장 명령: 다운로드 모드 재부팅 (우리 전용)

`CONFIG_BRIDGE_USB_REBOOT_CMD`(기본 on). 브리지가 USB PHY를 점유하면 COM 포트가
사라지므로 재플래시에 BOOT+RESET 버튼이 필요한데, 버튼에 손이 안 닿는 보드에서는
그것조차 불가능하다. 이 명령은 칩이 **스스로 ROM 시리얼 다운로드 모드로 재부팅**하게
한다 (`RTC_CNTL_OPTION1_REG`의 `FORCE_DOWNLOAD_BOOT` 비트 세팅 후 리셋 — RTC 도메인
이라 리셋을 넘어 살아남는다).

- `bRequest` = `CONFIG_BRIDGE_USB_REBOOT_CMD_CODE` (기본 64), 데이터 스테이지 없음.
- EP0 status 스테이지를 ACK한 뒤 **50ms 후** 리셋한다 (호스트가 성공을 보고 끊기도록).
- 호스트 도구: `tools/bridge_reboot.py` → 이후 `idf.py -p COMx flash`.

**i2c-tiny-usb 프로토콜의 일부가 아니다.** 커널 드라이버는 이 명령을 보내지 않는다.
WCID vendor code와도, `CMD_*`(0..7)와도 겹치면 안 된다 — `usb_reboot.c`의
`_Static_assert` 두 개가 빌드 타임에 막는다. 신뢰할 수 없는 호스트가 장치를 임의로
내릴 수 있게 하고 싶지 않으면 Kconfig에서 끄면 된다.

## 검증 기준 (프로토콜 상수 출처)

두 곳이 상수·동작의 authority다. 코드와 이 문서를 여기에 동기화한다.

- 리눅스 커널 `drivers/i2c/busses/i2c-tiny-usb.c` — VID/PID `id_table`, `CMD_*`,
  `STATUS_*`, setup 필드 매핑, `I2C_AQ_NO_ZERO_LEN_READ` 쿼크.
- Harbaum `I2C-Tiny-USB/firmware` — `GET_FUNC` 값(`I2C_FUNC_I2C|I2C_FUNC_SMBUS_EMUL`),
  255바이트 메시지 상한, ACK/NAK 상태 설정, `I2C_M_RD`(0x01) 읽기/쓰기 구분.
