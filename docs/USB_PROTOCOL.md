# USB 프로토콜 — i2c-tiny-usb 에뮬레이션 계약

| Field | Value |
| ------- | ------- |
| Type | technical-design |
| Audience | engineering |
| Status | draft |
| Source of truth | this document |
| Last reviewed | 2026-07-12 |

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

### 실패 후 버스 리셋 — **필수 불변식**

**모든** 실패한 전송 뒤에 `i2c_master_bus_reset()`을 호출한다. 타임아웃만이 아니라
**NAK 포함 전부**다. 구현: `main/i2c/i2c_bus.c`의 `finish()`.

이건 취향이 아니라 `esp_driver_i2c`의 결함을 우회하는 필수 조치다. NAK가 나면
드라이버의 하드웨어 FSM이 오염된 채 남고, 그 다음 전송은 둘 중 하나로 깨진다:

- 버스를 건드리지도 않고 즉시 `ESP_ERR_INVALID_STATE` 반환
  ([esp-idf#14030](https://github.com/espressif/esp-idf/issues/14030))
- 요청한 주소 대신 **직전 트랜잭션의 잔여 바이트**를 클럭 아웃 → 응답한 적 없는
  주소에서 장치를 "발견"함
  ([#14343](https://github.com/espressif/esp-idf/issues/14343),
  [#13547](https://github.com/espressif/esp-idf/issues/13547))

`i2c_master_probe()`는 더 나쁘다. 디바이스 경로가 적용하는 FSM-busy 가드를
건너뛰고, 상태가 `ACK_ERROR`/`TIMEOUT`이 **아니면 무조건 `ESP_OK`** 를 반환한다 —
즉 멈춘 FSM이 뱉는 가짜 `MST_COMPLETE`가 "장치 있음"으로 보고된다.

브리지는 본질적으로 NAK를 쏟아내는 물건이다(**`i2cdetect` 한 번 = NAK 약 110회**).
타임아웃에만 복구를 걸면 **첫 빈 주소 하나가 이후 모든 전송을 망가뜨린다.** 실패
경로에서 수백 마이크로초를 쓰는 대가로, 다음 트랜잭션이 정의된 상태에서 시작함을
보장한다.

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
- **드라이버는 NAK를 넘기지 못한다** → 실패 시 반드시 버스 리셋(§실패 후 버스 리셋).
  이 프로토콜은 NAK가 정상 동작인 워크로드라 이 규칙이 곧 정확성이다.
- 드라이버 접촉면은 `main/i2c/i2c_bus.c` **한 곳으로 격리**한다. 핸들 캐시·클럭
  변경·FSM 복구·원시 `esp_err_t` 기록이 전부 여기 있고, 그 위의 `bridge_i2c.c`는
  프로토콜 세그먼트 의미만 다룬다.

## WCID (MS OS 2.0) — Windows 전용 편의 기능

`CONFIG_BRIDGE_USB_WCID`(기본 on)를 켜면 Windows가 이 장치에 **WinUSB를 자동
바인딩**한다. Zadig로 손수 드라이버를 물릴 필요가 없어져 libusb/pyusb 호스트
(`tools/bridge_smoketest.py`)가 꽂자마자 동작한다. **리눅스에는 아무 영향이 없다** —
커널은 VID/PID로 붙고 이 디스크립터를 요청하지도 않는다.

구성 요소 (`main/usb/usb_wcid.c`):

- **BOS 디스크립터** — MS OS 2.0 platform capability. 호스트는 장치가 USB 2.1을
  말할 때만 BOS를 요청하므로, WCID가 켜지면 `bcdUSB`가 `0x0200` → **`0x0210`**으로
  올라간다. USB 2.1 ECN의 하한은 `0x0201`이고 그 값이 문제였다는 근거는 **없다** —
  WinUSB 바인딩을 망가뜨린 건 아래 compatible ID 스코프였다. `0x0210`은 현장에서
  검증된 MS OS 2.0 구현(TinyUSB `webusb_serial` 예제, Zephyr)이 보고하는 값이라
  거기에 맞춘 것이지, 그 자체가 수정은 아니다.
- **`bcdDevice`는 `0x0201`** — MS OS 2.0 세트를 고치면서 `0x0200`에서 올렸다.
  Windows가 일부 캐시(`usbflags`)를 VID/PID/`bcdDevice`로 키잉하므로, WCID가 깨진
  옛 빌드를 본 호스트가 캐시로 답하는 것을 막는 보조 장치다. 드라이버 판정이 실제로
  얹히는 **디바이스 노드는 시리얼로 키잉**되고 그 시리얼은 이제 칩마다 다르므로(아래),
  이건 이중 안전장치일 뿐이다. 커널은 이 값을 로그로만 찍으므로 리눅스엔 무영향.
- **`iSerialNumber`는 eFuse MAC에서 파생** (`CONFIG_BRIDGE_USB_SERIAL=""` 기본값,
  `usb_descriptors.c`). Windows 노드 키의 나머지 한 축이 시리얼이다. Kconfig에 상수를
  박으면 **이 펌웨어를 올린 모든 보드가 같은 시리얼**을 갖게 되어 한 호스트에서
  노드가 충돌하고, udev도 각 어댑터를 안정적인 `/dev/i2c-*` 심링크에 고정할 수 없다.
  MAC 기반 시리얼은 칩마다 유일하고 재플래시에도 안 변한다.
- **MS OS 2.0 디스크립터 세트** — set header → { compatible ID `WINUSB`,
  registry property `DeviceInterfaceGUIDs` }. ⚠️ feature는 **set header 바로 밑
  (디바이스 스코프)** 에 놓아야 한다. configuration subset + function subset으로
  감싸면 안 된다 — function subset은 compatible ID를 **function PDO** 스코프로
  묶는데, function PDO는 `usbccgp`가 붙는 **복합 장치에만** 존재한다. 이 장치는
  인터페이스 1개 + `bDeviceClass 0` + IAD 없음이라 비복합이므로 function PDO가
  아예 없고, compatible ID가 적용될 대상이 없어 `MS_COMP_WINUSB`가 디바이스
  노드에 도달하지 못한다. 결과는 드라이버 없이 코드 28 — 그런데 디스크립터 자체는
  구조상 완벽히 유효해서 원인을 찾기가 매우 어렵다. (TinyUSB `webusb_serial`
  예제가 subset을 쓰는 것은 그것이 복합 장치이기 때문이다.)
- **vendor 요청** `bRequest = CONFIG_BRIDGE_USB_WCID_VENDOR_CODE`(기본 32),
  `wIndex = 7`로 세트를 반환.

⚠️ **vendor code는 반드시 `CMD_*` 범위(0..7) 밖이어야 한다.** 안 그러면 프로토콜
명령을 가려버린다. Kconfig가 `range 8 255`로 강제하고, `usb_wcid.c`의
`_Static_assert`가 빌드 타임에 한 번 더 막는다.

## 확장 명령: 다운로드 모드 재부팅 (우리 전용)

`CONFIG_BRIDGE_USB_REBOOT_CMD`(기본 on). 브리지가 USB PHY를 점유하면 COM 포트가
사라지므로 재플래시에 BOOT+RESET 버튼이 필요한데, 버튼에 손이 안 닿는 보드에서는
그것조차 불가능하다. 이 명령은 칩이 **스스로 ROM 시리얼 다운로드 모드로 재부팅**하게
한다 (`RTC_CNTL_OPTION1_REG`의 `FORCE_DOWNLOAD_BOOT` 비트 세팅 후 리셋).

- `bRequest` = `CONFIG_BRIDGE_USB_REBOOT_CMD_CODE` (기본 64), 데이터 스테이지 없음.
- EP0 status 스테이지를 ACK한 뒤 **50ms 후** 리셋한다 (호스트가 성공을 보고 끊기도록).
- 호스트 도구: `tools/bridge_reboot.py` → 이후 `idf.py -p COMx flash`.

### 래치 수명 — 세우는 건 조건부, 지우는 건 자동

`FORCE_DOWNLOAD_BOOT`는 **RTC 도메인 래치**라 CPU 리셋을 넘어 살아남는다. 전원을
뽑기 전까지 **매 부팅마다** ROM 다운로드 모드로 들어간다는 뜻이다. 세우고 안 지우면
보드가 영구히 물린다(esptool이 USB-Serial-JTAG로 플래시할 때도 이 비트를 쓴다).

- **세움**: 호스트가 이 명령을 보낼 때만. 펌웨어가 스스로 세우지 않는다.
  비트만 세운다(`REG_SET_BIT`) — `OPTION1`의 나머지 비트는 우리 것이 아니다.
- **지움**: `app_main` 진입 즉시 **무조건**(`main.c`). **`app_main`에 도달했다는 것
  자체가 "이번 부팅은 다운로드 모드가 아니었다 = 래치는 역할을 다한 찌꺼기다"의
  증명**이다. ROM 부트로더는 `app_main`보다 먼저 이 비트를 읽으므로, 래치가 살아
  있으면 앱은 애초에 실행되지 않는다.
- 둘은 충돌하지 않는다: 리부트 명령은 비트를 세운 **직후 바로** `esp_restart()` 하므로
  그 사이에 `app_main`이 끼어들 틈이 없다.

**i2c-tiny-usb 프로토콜의 일부가 아니다.** 커널 드라이버는 이 명령을 보내지 않는다.
WCID vendor code와도, `CMD_*`(0..7)와도 겹치면 안 된다 — `usb_reboot.c`의
`_Static_assert` 두 개가 빌드 타임에 막는다. 신뢰할 수 없는 호스트가 장치를 임의로
내릴 수 있게 하고 싶지 않으면 Kconfig에서 끄면 된다.

## 확장 명령: I2C 디버그 판독 (우리 전용)

`CONFIG_BRIDGE_USB_DEBUG_CMD`(기본 on). `CMD_GET_STATUS`는 1바이트라
`IDLE`/`ACK`/`NAK` 셋밖에 말하지 못한다. 실제 wire NAK든, 드라이버가 뱉은
`ESP_ERR_INVALID_STATE`든, 타임아웃이든 **전부 `ADDRESS_NAK` 하나로 뭉개진다** —
호스트에서 죽은 버스와 거부된 인자가 구별되지 않는다. TinyUSB가 USB PHY를 가져간
뒤엔 시리얼 콘솔도 없으므로(§확장 명령: 다운로드 모드), 이 명령이 **장치의 유일한
관측 수단**이다.

- `bRequest` = `CONFIG_BRIDGE_USB_DEBUG_CMD_CODE` (기본 65), IN 데이터 11바이트.
- 호스트 도구: `tools/bridge_debug.py [addr]`.

| 오프셋 | 크기 | 내용 |
| ------ | ------ | ------ |
| 0..3 | `int32` LE | 마지막 `i2c_master_*` 호출의 **원시 `esp_err_t`** |
| 4 | `uint8` | 어떤 호출이었는지 (`i2c_bus_op_t`: 0=none, 1=probe, 2=write, 3=read, 4=write_read) |
| 5 | `uint8` | **SDA 패드 레벨** (0/1) |
| 6 | `uint8` | **SCL 패드 레벨** (0/1) |
| 7 | `uint8` | 현재 `STATUS_*` 바이트 |
| 8 | `uint8` | SDA 부팅 셀프테스트 비트 (아래) |
| 9 | `uint8` | SCL 부팅 셀프테스트 비트 |
| 10 | `uint8` | 빌드 플래그: bit0 = 내부 풀업 ON (`CONFIG_BRIDGE_I2C_INTERNAL_PULLUP`) |

라인 레벨은 GPIO 입력 레지스터 직독이다(I2C 페리페럴이 핀을 가져가도 입력 경로는
살아 있다). LOW는 누군가 버스를 잡고 있다는 확실한 증거다. 그러나 **HIGH는 풀업의
증거가 아니다** — 풀업이 하나도 없는 패드는 플로팅이고, 플로팅 ESP32-S3 입력은 누설
전하만으로 `1`을 읽는다. 실제로 이 오독 하나가 브링업 한 세션을 통째로 태웠다(내부
풀업이 꺼진 stale `sdkconfig`로 빌드 → 모든 전송 실패 → 그런데 SDA/SCL은 HIGH).

풀업 유무를 **증명**하는 것은 셀프테스트의 bit3뿐이다. 부팅 시 I2C 드라이버가 패드를
가져가기 전에 핀마다 4비트를 기록한다:

| 비트 | 의미 |
| ------ | ------ |
| bit0 | 내부 풀 없는 idle 레벨 (1이어도 아무 의미 없음 — bit3을 보라) |
| bit1 | LOW로 구동했을 때의 레벨 (0 = 이 핀이 진짜 그 배선 위에 있다) |
| bit2 | 릴리스 후 레벨 (1 = 뭔가가 되돌렸다) |
| bit3 | **내부 풀다운(~45k)을 걸었을 때의 레벨 (1 = 진짜 외부 풀업 존재)** |

I2C 규격 외부 풀업(2.2k~10k)은 내부 풀다운과의 분압에서 이기므로 1을 유지하고,
플로팅 패드는 0으로 끌려 내려온다. bit3=0인데 바이트 10의 내부 풀업 플래그도 0이면
**버스에 풀업이 전혀 없는 것**이며, 그 상태의 NAK는 슬레이브의 대답이 아니라 노이즈를
샘플링한 결과다. bit3=0 + 내부 풀업 ON은 짧은 배선에서 정상 동작한다(§SPEC 3.2).

WCID·reboot 코드와 겹치면 안 된다 — `usb_debug.c`의 `_Static_assert` 세 개가 막는다.

## 검증 기준 (프로토콜 상수 출처)

두 곳이 상수·동작의 authority다. 코드와 이 문서를 여기에 동기화한다.

- 리눅스 커널 `drivers/i2c/busses/i2c-tiny-usb.c` — VID/PID `id_table`, `CMD_*`,
  `STATUS_*`, setup 필드 매핑, `I2C_AQ_NO_ZERO_LEN_READ` 쿼크.
- Harbaum `I2C-Tiny-USB/firmware` — `GET_FUNC` 값(`I2C_FUNC_I2C|I2C_FUNC_SMBUS_EMUL`),
  255바이트 메시지 상한, ACK/NAK 상태 설정, `I2C_M_RD`(0x01) 읽기/쓰기 구분.
