<!-- SPDX-License-Identifier: CC-BY-4.0 -->

# 5G SA на Ubuntu с USRP B200, Samsung Galaxy S21+ и SIM sysmocom

Схема стенда — **Samsung с тестовой USIM ↔ USRP B200 по радио ↔ OAI gNB на Ubuntu ↔ OAI CN5G в Docker ↔ локальный сервер трафика**. Нужна одна B200. Инструкция рассчитана на Ubuntu на лабораторном ПК, USB 3, PC/SC-считыватель, тестовую карту sysmocom с комплектом данных и работу на согласованной лабораторной частоте.

## 1. Какой запуск повторяем

В отчёте за 23–29 ноября gNB на B200 получил `NGSetupResponse`, программный OAI nrUE на второй B200 зарегистрировался и поднял PDU-сессию. Позднее nrUE потерял синхронизацию. Для первого прогона с телефоном берём тот же gNB и радиопрофиль, а роль UE выполняет Samsung. [Отчёт за 23–29 ноября](../../reports/Отчет_23.11-29.11.md) · [Исходная инструкция B200](USRP_B200_Ubuntu.md)

| Параметр | Значение | Источник |
|---|---|---|
| OAI RAN | `l2-counters`, `dce0ffe09a` | Последний отчёт |
| Радио | n78 TDD, 106 PRB / 40 МГц, SCS 30 кГц, PCI 0, 1×1 | Последний отчёт и конфиг gNB |
| SSB и дискретизация | ARFCN 641280 / 3619,2 МГц, 46,08 MSps с `-E` | Конфиг и журнал gNB |
| PLMN и TAC | MCC `001`, MNC `01` длиной 2, TAC 1 | Конфиги gNB и AMF |
| Срез и DNN | SST 1, SD не задан в gNB, в подписке `FFFFFF`, DNN `oai` | Конфиги gNB, ядра и журнал nrUE |
| IMSI | `001010000000001` | Журнал nrUE и шаблон базы ядра |
| Сеть Docker | `192.168.70.128/26` | Шаблон Compose |
| AMF / адрес хоста gNB / UPF / сервер трафика | `192.168.70.132` / `192.168.70.129` / `192.168.70.134` / `192.168.70.135` | Конфиг gNB и шаблон Compose |

Дальше предполагается собственное ядро лабораторного стенда и выделенный под этот прогон тестовый IMSI. Если тот же IMSI сейчас занят другим UE, выключи его перед тестом. Если IMSI используется другими участниками, сначала выдели отдельную подписку в ядре.

Samsung указывает поддержку n78 для семейства SM-G996B. У преподавателя SM-G996B работал в n78 SA. На данном SM-G996B/DS с прошивкой G996BXXU3BUKG доступность SA для тестовой SIM проверяем регистрацией. Начни со штатных настроек телефона. [Характеристики Samsung](https://www.samsung.com/nz/business/smartphones/galaxy-s/galaxy-s21-5g-g996-sm-g996bidgxnz/)

## 2. Ubuntu, UHD и сборка gNB

Если работаешь на том же ПК, сначала проверь существующую сборку и версию UHD. На новом ПК получи ту же версию исходников. Команда `git clone` нужна для нового каталога. Для приватного репозитория понадобится доступ к нему.

```bash
sudo apt update
sudo apt install -y git ca-certificates curl ripgrep
git clone https://github.com/annkits/OAI5G-L2-Metrics.git "$HOME/openairinterface5g"
cd "$HOME/openairinterface5g"
git switch --detach dce0ffe09a
git log -1 --oneline
```

На свежей Ubuntu установи зависимости и образы UHD. В прошлом прогоне использовался UHD 4.11.0. Запиши фактическую версию, которую получишь на новом ПК.

```bash
cd "$HOME/openairinterface5g/cmake_targets"
./build_oai -I -w USRP
sudo uhd_images_downloader
sudo udevadm control --reload-rules
sudo udevadm trigger
uhd_config_info --version
```

Подключи B200 напрямую по USB 3, проверь антенны для n78 и их подключение к RF-портам лабораторного стенда. Для TX-теста и запуска gNB используй экранированный стенд или согласованные условия работы в эфире. При нескольких платах скопируй серийный номер платы gNB из вывода UHD.

```bash
lsusb -t
uhd_find_devices
uhd_usrp_probe --args "type=b200"
```

Ищи `5000M` в дереве USB и `Operating over USB 3` в UHD. Для новой машины проверь поток, близкий к рабочему. Перед тестом останови процессы, которые уже используют USRP.

```bash
dpkg -L uhd-host | rg 'benchmark_rate$'
/usr/libexec/uhd/examples/benchmark_rate --args "type=b200" \
  --rx_rate 46.08e6 --tx_rate 46.08e6 --duration 30
```

Если найден другой путь, используй его. В устойчивом режиме счётчики потерь, overruns и underruns должны оставаться около нуля. При систематических потерях проверь кабель, USB-порт и нагрузку ПК. При наличии `cpupower` можно выполнить `sudo cpupower frequency-set -g performance` и повторить тест.

```bash
cd "$HOME/openairinterface5g"
mkdir -p build
cd build
cmake .. -GNinja -DOAI_USRP=ON
ninja nr-softmodem oai_usrpdevif params_libconfig
ls -l nr-softmodem liboai_usrpdevif.so libparams_libconfig.so
ldd liboai_usrpdevif.so | rg 'uhd|not found'
```

## 3. Ядро OAI CN5G и подписка

Используй каталог ядра с прошлого запуска. На новом ПК скопируй шаблон из той же версии RAN. Сначала проверь `docker compose version` и `docker info`. Если Docker отсутствует, установи Docker Engine и Compose plugin по инструкции для Ubuntu. При необходимости используй `sudo docker` в командах ниже. [Установка Docker Engine](https://docs.docker.com/engine/install/ubuntu/) · [Шаблон ядра OAI](tutorial_resources/oai-cn5g/docker-compose.yaml)

На новой Ubuntu при отсутствии Docker можно выполнить установку из исходной инструкции. После добавления пользователя в группу docker заново войди в сеанс.

```bash
sudo apt install -y ca-certificates curl
sudo install -m 0755 -d /etc/apt/keyrings
sudo curl -fsSL https://download.docker.com/linux/ubuntu/gpg -o /etc/apt/keyrings/docker.asc
sudo chmod a+r /etc/apt/keyrings/docker.asc
echo "deb [arch=$(dpkg --print-architecture) signed-by=/etc/apt/keyrings/docker.asc] https://download.docker.com/linux/ubuntu $(. /etc/os-release && echo "${UBUNTU_CODENAME:-$VERSION_CODENAME}") stable" | sudo tee /etc/apt/sources.list.d/docker.list > /dev/null
sudo apt update
sudo apt install -y docker-ce docker-ce-cli containerd.io docker-buildx-plugin docker-compose-plugin
sudo usermod -a -G docker $(whoami)
# перелогиниться или перезагрузиться
```

```bash
if [ ! -e "$HOME/oai-cn5g" ]; then
  cp -r "$HOME/openairinterface5g/doc/tutorial_resources/oai-cn5g" "$HOME/oai-cn5g"
fi
cd "$HOME/oai-cn5g"
docker compose config --services
docker compose pull
docker compose up -d
docker compose ps
ip -4 addr show dev oai-cn5g
```

На существующем рабочем ПК достаточно `docker compose up -d`, если нужные образы уже скачаны. Сверь имена сервисов и IP, если ядро перенесено с другого ПК. `oai-cn5g` должен иметь IP `192.168.70.129`, а AMF — `192.168.70.132`. При конфликте подсетей сначала проверь `ip route` и `docker network ls`. В шаблоне gNB одновременно использует адрес хоста для N2 (NGAP до AMF) и N3 (GTP-U до UPF). [Конфиг gNB](../targets/PROJECTS/GENERIC-NR-5GC/CONF/gnb.sa.band78.fr1.106PRB.usrpb210.conf)

### 3.1 Куда идут ключи

Для этого прогона оставляем IMSI из прошлой подписки, а в 5GC подставляем **K и OPc из комплекта конкретной карты**. Для AKA оба ключа — по 32 шестнадцатеричных символа. Поле с пометкой `OP` имеет другое значение, его нельзя подставить в `OPc`. ADM нужен только на считывателе. ICCID нужен для сверки карты с комплектом. Срез, DNN, адрес UPF и APN телефона берём из рабочего ядра.

### 3.2 Проверка и обновление MySQL

Следующие команды рассчитаны на сервис `mysql` из шаблона OAI. Пароль берётся из окружения внутри контейнера. Вывод проверки показывает только идентификаторы, алгоритм и длины полей.

```bash
cd "$HOME/oai-cn5g"
docker compose exec -T mysql sh -c 'exec mysql -uroot -p"$MYSQL_ROOT_PASSWORD" oai_db' <<'SQL'
SELECT ueid, authenticationMethod, algorithmId,
       CHAR_LENGTH(encPermanentKey) AS k_length,
       CHAR_LENGTH(encOpcKey) AS opc_length
FROM AuthenticationSubscription WHERE ueid = '001010000000001';
SELECT ueid, servingPlmnid, singleNssai, JSON_KEYS(dnnConfigurations) AS dnns
FROM SessionManagementSubscriptionData WHERE ueid = '001010000000001';
SQL
```

Ожидается по одной строке в каждой таблице и DNN `oai` в подписке PLMN `00101`. Если строки расходятся, сначала проверь, что запущен именно шаблон прошлого стенда. Для сохранения исходной базы и нового профиля создай закрытый каталог.

```bash
install -d -m 700 "$HOME/.local/state/oai-sim"
cd "$HOME/oai-cn5g"
(
  umask 077
  docker compose exec -T mysql sh -c 'exec mysqldump -uroot -p"$MYSQL_ROOT_PASSWORD" --no-tablespaces oai_db' \
    > "$HOME/.local/state/oai-sim/oai_db-before-$(date +%Y%m%d-%H%M%S).sql"
)
```

Выполни следующий блок в Bash. Он запросит K и OPc без эха, проверит формат и подготовит SQL для того же IMSI. Поле `protectionParameterId` синхронизируется с K по структуре исходной строки OAI. SQN, подписка на срез и DNN сохраняются.

```bash
(
  umask 077
  read -rsp 'K (32 hex): ' card_k
  printf '\n'
  read -rsp 'OPc (32 hex): ' card_opc
  printf '\n'
  if [[ ! $card_k =~ ^[[:xdigit:]]{32}$ || ! $card_opc =~ ^[[:xdigit:]]{32}$ ]]; then
    printf '%s\n' 'Проверь формат K и OPc.' >&2
    exit 1
  fi
  cat > "$HOME/.local/state/oai-sim/subscriber.sql" <<SQL
UPDATE AuthenticationSubscription
SET encPermanentKey = '$card_k', protectionParameterId = '$card_k',
    encOpcKey = '$card_opc'
WHERE ueid = '001010000000001' AND authenticationMethod = '5G_AKA'
  AND algorithmId = 'milenage';
SELECT ROW_COUNT() AS changed_rows;
SQL
)
```

Примени профиль к работающей базе.

```bash
cd "$HOME/oai-cn5g"
docker compose exec -T mysql sh -c 'exec mysql -uroot -p"$MYSQL_ROOT_PASSWORD" oai_db' \
  < "$HOME/.local/state/oai-sim/subscriber.sql"
```

Обычно `changed_rows = 1` при первом применении и `0` при повторном. Если при первой попытке вышел ноль, проверь строку подписки запросом выше и сверь локально, были ли там уже эти ключи. Для сохранения SQN между прогонами используй `docker compose stop` и `docker compose up -d`. После создания новой базы из штатного SQL примени сохранённый `subscriber.sql` ещё раз. Его и дамп держи локально, вне репозитория.

## 4. Перепрограммирование тестовой USIM через pySim

Основной сценарий — записать лабораторный IMSI и длину MNC, используя выданные K и OPc карты. Если выданный профиль Milenage/OPc уже установлен, этих двух полей SIM достаточно. Для SJA2 ниже есть отдельный шаг проверки и при необходимости записи ключей. Название sysmocom на упаковке обозначает производителя. Точную модель определяем до записи. [Руководство pySim-shell](https://downloads.osmocom.org/docs/pysim/master/html/shell.html) · [Руководство sysmocom для SJA2](https://sysmocom.de/manuals/sysmousim-manual.pdf)

### 4.1 Установка и считыватель

```bash
sudo apt update
sudo apt install -y git python3-venv python3-dev build-essential \
  pcscd pcsc-tools libccid libpcsclite-dev pkg-config
sudo systemctl start pcscd.socket
git clone https://gitea.osmocom.org/sim-card/pysim.git "$HOME/pysim"
cd "$HOME/pysim"
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
git rev-parse --short HEAD
pcsc_scan
```

Признаки готовности — имя считывателя, состояние `Card inserted` и ATR. Останови сканирование через Ctrl+C перед запуском pySim. При отсутствии считывателя проверь USB и `systemctl status pcscd.socket pcscd.service`. При нескольких считывателях определи их индекс по выводу `pcsc_scan`.

### 4.2 Чтение и сверка перед записью

```bash
cd "$HOME/pysim"
source .venv/bin/activate
umask 077
EDITOR=nano python ./pySim-shell.py -p 0
```

Дальше команды вводятся **в приглашении pySim-shell**. Сохрани исходные IMSI и длину MNC в локальной записи, чтобы при необходимости восстановить их. Сверь ICCID с выданным комплектом и модель с маркировкой/выводом утилиты.

```text
select MF
select EF.ICCID
read_binary_decoded
select ADF.USIM
select EF.IMSI
read_binary_decoded
select ADF.USIM
select EF.AD
read_binary_decoded
```

Если карта определяется иначе, но открывает `ADF.USIM` и оба файла, для записи IMSI и EF.AD используй описанный ниже стандартный формат после сверки ADM с руководством своей модели. Для проверки ключевых файлов используй руководство именно этой модели.

### 4.3 Авторизация и запись

В той же сессии выполни `verify_adm ВЫДАННЫЙ_ADM`, подставив значение из комплекта карты. Сохраняй ведущие нули. Для значения, выданного именно в виде raw hex, формат указан в `help verify_adm` (`--pin-is-hex`). Успешная проверка возвращает приглашение без исключения. При ошибке сразу остановись и перепроверь ICCID, тип ADM и формат. По руководству Osmocom у sysmocom три неверные попытки подряд могут заблокировать ADM1.

Запиши IMSI. В EF.AD измени только поле длины MNC, если оно отличается от 2. Если в выводе твоей версии pySim оно вложено в объект, укажи этот путь, например `extensions.mnc_len` вместо `mnc_len`. При отсутствии поля сначала сверь формат EF.AD с руководством карты.

```text
select ADF.USIM
select EF.IMSI
update_binary_decoded '{"imsi":"001010000000001"}'
read_binary_decoded
select ADF.USIM
select EF.AD
read_binary_decoded
update_binary_decoded --json-path mnc_len 2
read_binary_decoded
```

Ожидаемые результаты — строка `001010000000001` и число `2`. Для SJA2 ICCID фиксированный. Для данного теста важны файлы приложения USIM, которое выбирает телефон.

### 4.4 Проверка K и OPc для sysmoISIM-SJA2

При подтверждённой SJA2 в той же авторизованной сессии можно прочитать файл аутентификации. Команда может вывести реальные ключи. Выполни её в локальном терминале без записи сессии.

```text
select ADF.USIM
select EF.USIM_AUTH_KEY
read_binary_decoded
```

Сверь `cfg.algorithm = milenage`, `cfg.use_opc_instead_of_op = true`, `key` и `op_opc` с выданными значениями. Если всё совпадает, запись ключей завершена на стороне ядра. Если выданные ключи требуется записать и карта показывает поддерживаемый профиль Milenage, выполни `edit_binary_decoded` в выбранном файле. В открытом JSON укажи выданный K в `key`, OPc в `op_opc` и `true` в `cfg.use_opc_instead_of_op`. Сохрани остальные поля JSON. В nano для сохранения нажми Ctrl+O, Enter, затем Ctrl+X. Снова прочитай файл и сравни. Если модель, формат файла или алгоритм отличается, сверь их с руководством карты перед записью. [Описание файла EF.USIM_AUTH_KEY в исходниках pySim](https://github.com/osmocom/pysim/blob/master/pySim/sysmocom_sja2.py)

Выйди из pySim через `quit`. Для контрольного считывания можно вынуть и снова вставить карту, открыть pySim и повторить чтение `ADF.USIM/EF.IMSI` и `ADF.USIM/EF.AD`. SQN и настройки SUCI оставь как в выданном профиле карты. Если AMF затем покажет зашифрованный SUCI, а ядро его не разрешает, проверь настройки SUCI карты и ядра по руководству Osmocom. [Руководство Osmocom по SUCI](https://downloads.osmocom.org/docs/pysim/master/html/suci-tutorial.html)

## 5. Запуск gNB и подключение Samsung

Перед включением радио проверь, что Compose показывает запущенные сервисы ядра. Поменяй `328924A` на серийный номер своей платы gNB, если он отличается от указанного в отчёте.

```bash
cd "$HOME/openairinterface5g/build"
mkdir -p "$HOME/oai-logs"
sudo ./nr-softmodem \
  -O ../targets/PROJECTS/GENERIC-NR-5GC/CONF/gnb.sa.band78.fr1.106PRB.usrpb210.conf \
  '--gNBs.[0].min_rxtxtime' 6 \
  '--RUs.[0].sdr_addrs' 'type=b200,serial=328924A' \
  -E --continuous-tx 2>&1 | tee "$HOME/oai-logs/gnb-$(date +%Y%m%d-%H%M%S).log"
```

В логе ищи открытие нужной B200, 1 TX / 1 RX, частоту и 46,08 MSps, затем `NGSetupResponse`. Имя конфига содержит B210, а блок RU в нём задан для 1×1. `-E` включает дискретизацию 3/4, `--continuous-tx` сохраняет режим TX прошлого прогона, `min_rxtxtime=6` задаёт минимальный интервал для передачи ответа UE. В этой версии OAI SA используется по умолчанию. [Туториал OAI для COTS UE](NR_SA_Tutorial_COTS_UE.md)

1. Вставь тестовую USIM в Samsung. В **Настройки → Подключения → Диспетчер SIM-карт** выбери её для мобильных данных. На время теста можно отключить вторую SIM.
2. В **Мобильные сети → Режим сети** выбери режим с 5G. Если отдельного переключателя SA нет, начни с доступного штатного режима 5G.
3. В **Мобильные сети → Точки доступа** создай APN. Имя можно дать `OAI`, поле APN — `oai`, тип APN — `default`, протокол — IPv4. Если интерфейс показывает MCC/MNC, проверь `001` и `01`. Сохрани APN и выбери его. Если телефон уже получил подходящий APN, проверь его значение.
4. Отключи Wi-Fi, включи мобильные данные, переключи авиарежим и дождись регистрации. Если автоматический выбор сети не сработал, выполни ручной поиск и выбери `00101`, если сеть отображается под этим кодом.
5. Параллельно следи за gNB и ядром.

```bash
cd "$HOME/oai-cn5g"
docker compose logs -f --tail=80 oai-amf oai-ausf oai-udm oai-smf oai-upf
```

Ожидаемая цепочка — PRACH/Random Access → RRC → NAS Registration и успешная аутентификация → PDU Session Setup для `oai`. На gNB ищи `NGAP_PDUSESSION_SETUP_RESP` или сообщения установления PDU-сессии/GTP-U. Адрес UE будет из сети подписки. Его точное значение возьми из лога SMF/UPF.

### 5.1 Проверка данных и Grafana

В шаблоне есть контейнер `oai-ext-dn` с `iperf3` на `192.168.70.135`. С телефона можно проверить ping или запустить клиент iperf3 в сторону `192.168.70.135`, порт 5201, пока Wi-Fi выключен. Для iperf3 сначала проверь, что сервер слушает.

```bash
cd "$HOME/oai-cn5g"
docker exec oai-ext-dn ip route
docker exec oai-ext-dn ss -lnt
```

В маршруте должно быть `10.0.0.0/16 via 192.168.70.134`. Если сервер не запустился, на этапе проверки можно выполнить `docker exec oai-ext-dn iperf3 -s` в отдельном терминале. Достаточный результат — успешная регистрация, активная PDU-сессия и двусторонний локальный трафик. Для демонстрации интернет и отдельный NAT не требуются.

Если нужны графики, создай каталог `/tmp/l2_counters`, запусти Compose из `common/utils/l2_counters/monitoring` и добавь к команде gNB `--l2_counters.enabled 1 --l2_counters.path /tmp/l2_counters/gnb.json`. Grafana доступна на порту 3001. Счётчики будут со стороны gNB. [Мониторинг из исходной инструкции](USRP_B200_Ubuntu.md#7-мониторинг-influxdb--telegraf--grafana)

## 6. Если соединение не поднимается

| Наблюдение | Следующая проверка |
|---|---|
| UHD не видит B200 / USB 2 / постоянные `U`, `O`, `L` | Кабель, USB 3, FPGA-образы и `benchmark_rate`. Сверь UHD и режим `-E`. |
| Нет `NGSetupResponse` | Проверь состояние AMF, `ip -4 addr show dev oai-cn5g`, адреса N2/N3 и согласование PLMN/TAC. |
| AMF подключён, gNB не видит попыток Random Access | Проверь уровень радио, антенны и условия работы на согласованной частоте. Сверь режим 5G и активную SIM на телефоне. Прошлый nrUE искал SSB с заданными параметрами, Samsung выполняет собственный поиск. При необходимости сравни с заведомо рабочим лабораторным SA-телефоном. |
| Есть RRC, AMF/UDM не находит абонента | Сверь IMSI из события AMF с `EF.IMSI`, длину MNC и наличие строки в БД. Для проблем SUCI проверь, как ядро разрешает идентификатор. |
| `Authentication Failure` / MAC failure | Сверь K, OPc и режим Milenage/OPc карты с профильной строкой MySQL. При явном synchronization failure проверь логи AKA/AUTS и SQN ядра. |
| Регистрация есть, PDU-сессия отклоняется | Сверь выбранный APN `oai`, протокол IPv4, SST и разрешённые DNN в подписке. |
| PDU-сессия есть, трафика нет | Проверь GTP-U, адрес UE, маршрут в `oai-ext-dn`, сервер теста и выключенный Wi-Fi. |
| Связь поднялась, потом пропала | Сохрани логи gNB и ядра с одним интервалом времени. Сопоставь ухудшение радио, сообщения RLF и ошибки UHD. |

Если радиотракт устойчиво не выдерживает 106 PRB, после диагностики можно проверить готовый [профиль B200 на 51 PRB](../ci-scripts/conf_files/gnb.sa.band78.51prb.usrpb200.conf). Перед запуском отдельно согласуй его частоту, сеть и адреса. Первый прогон по этой инструкции использует проверенные 106 PRB.

## 7. Повторный запуск и остановка

1. После перезагрузки запусти ядро командой `docker compose up -d` из `~/oai-cn5g`, проверь контейнеры и адрес моста.
2. Запусти gNB командой из раздела 5, дождись `NGSetupResponse`. SIM программируется один раз на профиль. Если карта уже настроена, вставь её в телефон и повтори регистрацию.
3. Для отчёта сохрани версии OAI и UHD, конфиг без секретов, ревизию pySim, наблюдавшиеся этапы регистрации и результат локального теста. Исключи ADM, K, OPc и дампы БД.
4. По окончании выключи мобильные данные или авиарежимом отсоедини телефон, останови gNB через Ctrl+C и выполни `docker compose stop` из каталога ядра.
