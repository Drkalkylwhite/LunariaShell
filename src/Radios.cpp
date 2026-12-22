#include <winsock2.h>
#include <windows.h>
#include <wlanapi.h>
#include <bluetoothapis.h>
#include <setupapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <QtConcurrentRun>
#include <QThread>
#include <QUuid>
#include <QMap>
#include <QSet>
#include "Radios.h"

namespace {
QVariantMap reply(QString status, QVariantList rows = {}, int radioOn = -1) {
    QVariantMap m{{"status", status}, {"rows", rows}};
    if (radioOn >= 0) m["enabled"] = (radioOn != 0);
    return m;
}

struct Wlan {
    HANDLE handle=nullptr;
    WLAN_INTERFACE_INFO_LIST *interfaces=nullptr;
    ~Wlan() {
        if (interfaces) WlanFreeMemory(interfaces);
        if (handle) WlanCloseHandle(handle,nullptr);
    }
};

QString failure(DWORD code) {
    if (code == ERROR_SERVICE_NOT_ACTIVE) return "Служба автонастройки WLAN не запущена";
    if (code == ERROR_SERVICE_DISABLED) return "Служба автонастройки WLAN отключена";
    if (code == ERROR_ACCESS_DENIED) return "Нет доступа. Проверьте разрешение на геолокацию в Windows";
    return QString("Ошибка Wi-Fi · код %1").arg(code);
}

int queryRadioPower(bool bt) {
    try {
        using namespace winrt::Windows::Devices::Radios;
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Guard { ~Guard() { winrt::uninit_apartment(); } } guard;
        auto radios = Radio::GetRadiosAsync().get();
        const auto kind = bt ? RadioKind::Bluetooth : RadioKind::WiFi;
        for (uint32_t i = 0; i < radios.Size(); ++i) {
            auto r = radios.GetAt(i);
            if (r.Kind() == kind)
                return r.State() == RadioState::On ? 1 : 0;
        }
    } catch (...) {}
    return -1;
}

QString setRadioPower(bool bt, bool enable) {
    try {
        using namespace winrt::Windows::Devices::Radios;
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Guard { ~Guard() { winrt::uninit_apartment(); } } guard;
        auto radios = Radio::GetRadiosAsync().get();
        const auto kind = bt ? RadioKind::Bluetooth : RadioKind::WiFi;
        for (uint32_t i = 0; i < radios.Size(); ++i) {
            auto r = radios.GetAt(i);
            if (r.Kind() == kind) {
                auto st = r.SetStateAsync(enable ? RadioState::On : RadioState::Off).get();
                if (st == RadioAccessStatus::Allowed) return {};
                return "Windows отклонила переключение адаптера";
            }
        }
        return bt ? "Адаптер Bluetooth не найден" : "Адаптер Wi-Fi не найден";
    } catch (...) {
        return "Не удалось изменить состояние адаптера";
    }
}

QVariantMap wireless(QString target, QString password, bool doForget = false) {
    const int radioOn = queryRadioPower(false);
    Wlan w;
    DWORD version=0;
    DWORD err = WlanOpenHandle(2,nullptr,&version,&w.handle);
    if (err) return reply(failure(err), {}, radioOn);
    err = WlanEnumInterfaces(w.handle,nullptr,&w.interfaces);
    if (err) return reply(failure(err), {}, radioOn);
    if (!w.interfaces->dwNumberOfItems) return reply("Адаптер Wi-Fi не найден", {}, radioOn);
    if (radioOn == 0) return reply("Wi-Fi выключен", {}, 0);

    QVariantList rows;
    QString status;
    if (target.isEmpty()) {
        for (DWORD i=0;i<w.interfaces->dwNumberOfItems;++i)
            WlanScan(w.handle,&w.interfaces->InterfaceInfo[i].InterfaceGuid,nullptr,nullptr,nullptr);
        QThread::msleep(1200);
    }
    const bool disconnect=target.startsWith("disconnect:");
    if (disconnect) target.remove(0,11);
    bool handled=false;

    for (DWORD i=0;i<w.interfaces->dwNumberOfItems;++i) {
        const auto guid=w.interfaces->InterfaceInfo[i].InterfaceGuid;
        for (int pass=0; pass<2; ++pass) {
            WLAN_AVAILABLE_NETWORK_LIST *list=nullptr;
            err=WlanGetAvailableNetworkList(w.handle,&guid,0,nullptr,&list);
            if (err) { status=failure(err); break; }
            bool retry=false;
            QMap<QString, int> seenByName;
            for (DWORD j=0;j<list->dwNumberOfItems;++j) {
                auto &n=list->Network[j];
                if (!n.dot11Ssid.uSSIDLength || n.dot11BssType != dot11_BSS_type_infrastructure) continue;
                QByteArray ssid(reinterpret_cast<char *>(n.dot11Ssid.ucSSID),int(n.dot11Ssid.uSSIDLength));
                QString name=QString::fromUtf8(ssid);
                const bool active=n.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED;
                const bool saved=n.strProfileName[0]!=0;
                const bool isWpa3 = (n.dot11DefaultAuthAlgorithm == DOT11_AUTH_ALGO_WPA3_SAE ||
                                     n.dot11DefaultAuthAlgorithm == DOT11_AUTH_ALGO_WPA3);
                const bool isWpa2 = (n.dot11DefaultAuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK);
                const bool personal = (isWpa2 || isWpa3) &&
                                      (n.dot11DefaultCipherAlgorithm == DOT11_CIPHER_ALGO_CCMP ||
                                       n.dot11DefaultCipherAlgorithm == DOT11_CIPHER_ALGO_GCMP_256);
                const QString key=QUuid(guid).toString()+QString::fromLatin1(ssid.toHex())+
                    "/"+QString::number(n.dot11DefaultAuthAlgorithm);

                if (doForget && !handled && key == target && saved) {
                    handled = true;
                    err = WlanDeleteProfile(w.handle, &guid, n.strProfileName, nullptr);
                    status = err ? failure(err) : "Профиль сети удалён";
                    retry = !err;
                    break;
                }

                if (handled && key==target && pass==1)
                    status = active!=disconnect ? (active ? "Подключено" : "Отключено") :
                        "Изменение не подтверждено. Обновите список";
                if (!doForget && !handled && key==target) {
                    handled=true;
                    if (active!=disconnect) {
                        status="Состояние сети изменилось";
                    } else if (active) err=WlanDisconnect(w.handle,&guid,nullptr);
                    else {
                        WLAN_CONNECTION_PARAMETERS p{};
                        p.dot11BssType=dot11_BSS_type_infrastructure;
                        p.pDot11Ssid=&n.dot11Ssid;
                        QString xml;
                        if (saved) {
                            p.wlanConnectionMode=wlan_connection_mode_profile;
                            p.strProfile=n.strProfileName;
                        } else if (!n.bSecurityEnabled) {
                            p.wlanConnectionMode=wlan_connection_mode_discovery_unsecure;
                        } else if (personal && password.size()>=8 && password.size()<=63) {
                            const QString authTag = isWpa3 ? QStringLiteral("WPA3SAE") : QStringLiteral("WPA2PSK");
                            xml=QStringLiteral("<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"
                                "<name>Lunaria</name><SSIDConfig><SSID><hex>%1</hex></SSID></SSIDConfig>"
                                "<connectionType>ESS</connectionType><connectionMode>manual</connectionMode>"
                                "<MSM><security><authEncryption><authentication>%2</authentication>"
                                "<encryption>AES</encryption><useOneX>false</useOneX></authEncryption>"
                                "<sharedKey><keyType>passPhrase</keyType><protected>false</protected>"
                                "<keyMaterial>%3</keyMaterial></sharedKey></security></MSM></WLANProfile>")
                                .arg(QString::fromLatin1(ssid.toHex()), authTag, password.toHtmlEscaped());
                            p.wlanConnectionMode=wlan_connection_mode_temporary_profile;
                            p.strProfile=reinterpret_cast<LPCWSTR>(xml.utf16());
                        } else {
                            WlanFreeMemory(list);
                            return reply(personal ? "Пароль должен содержать 8–63 символа" : "Настройте профиль в Windows", {}, radioOn);
                        }
                        err=WlanConnect(w.handle,&guid,&p,nullptr);
                        xml.fill(QChar(0));
                    }
                    if (!err && active==disconnect) {
                        status=active ? "Запрошено отключение" : "Запрошено подключение";
                        retry=true;
                        break;
                    }
                    if (err) status=failure(err);
                }
                const QString secLabel = isWpa3 ? QStringLiteral("WPA3") : isWpa2 ? QStringLiteral("WPA2") : QStringLiteral("Профиль Windows");
                QVariantMap row{{"id",key},{"name",name},{"active",active},{"saved",saved},{"level",int(n.wlanSignalQuality)},
                    {"secure",bool(n.bSecurityEnabled)},{"password",!saved && personal && !active},
                    {"external",!active && !saved && n.bSecurityEnabled && !personal},
                    {"detail",active ? "Подключено" : saved ? "Сохранено" : !n.bSecurityEnabled ? "Открытая сеть" : secLabel}};
                // Deduplicate same SSID across bands, preferring active or stronger signal
                if (seenByName.contains(name)) {
                    const int idx = seenByName[name];
                    const auto prev = rows[idx].toMap();
                    if (active || (!prev["active"].toBool() && int(n.wlanSignalQuality) > prev["level"].toInt()))
                        rows[idx] = row;
                } else {
                    if (active) {
                        rows.prepend(row);
                        for (auto it = seenByName.begin(); it != seenByName.end(); ++it) it.value()++;
                        seenByName[name] = 0;
                    } else {
                        seenByName[name] = int(rows.size());
                        rows.append(row);
                    }
                }
            }
            WlanFreeMemory(list);
            if (!retry) break;
            const auto prefix=QUuid(guid).toString();
            rows.removeIf([&](const QVariant &v){return v.toMap()["id"].toString().startsWith(prefix);});
            QThread::msleep(2000);
        }
    }
    if (!target.isEmpty() && !handled) status="Сеть больше не доступна";
    return reply(status.isEmpty() && rows.isEmpty() ? "Сетей нет. Проверьте Wi-Fi" : status, rows, radioOn);
}

int charge(const QString &address) {
    static const DEVPROPKEY battery={{0x104ea319,0x6ee2,0x4701,{0xbd,0x47,0x8d,0xdb,0xf4,0x25,0xbb,0xe5}},2};
    auto devices=SetupDiGetClassDevsW(nullptr,nullptr,nullptr,DIGCF_ALLCLASSES|DIGCF_PRESENT);
    if (devices==INVALID_HANDLE_VALUE) return -1;
    SP_DEVINFO_DATA info{sizeof(info)};
    int result=-1;
    for (DWORD i=0;SetupDiEnumDeviceInfo(devices,i,&info);++i) {
        wchar_t instance[1024]{};
        if (!SetupDiGetDeviceInstanceIdW(devices,&info,instance,1024,nullptr) ||
            !QString::fromWCharArray(instance).contains(address,Qt::CaseInsensitive)) continue;
        DEVPROPTYPE type=0;
        BYTE level=0;
        if (SetupDiGetDevicePropertyW(devices,&info,&battery,&type,&level,1,nullptr,0) &&
            type==DEVPROP_TYPE_BYTE && level<=100) {result=level;break;}
    }
    SetupDiDestroyDeviceInfoList(devices);
    return result;
}

void appendBleDevices(QVariantList &rows, const QSet<QString> &seenAddresses) {
    try {
        using namespace winrt::Windows::Devices::Enumeration;
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Guard { ~Guard() { winrt::uninit_apartment(); } } guard;
        // Paired BLE devices (System.Devices.Aep.ProtocolId = {bb7bb05e-5972-42b5-94fc-76eaa7084d49})
        winrt::hstring aqs(L"System.Devices.Aep.ProtocolId:=\"{bb7bb05e-5972-42b5-94fc-76eaa7084d49}\" AND System.Devices.Aep.IsPaired:=System.StructuredQueryType.Boolean#True");
        winrt::Windows::Foundation::Collections::IVector<winrt::hstring> props =
            winrt::single_threaded_vector<winrt::hstring>({
                L"System.Devices.Aep.IsConnected",
                L"System.Devices.Aep.DeviceAddress"
            });
        auto devs = DeviceInformation::FindAllAsync(aqs, props, DeviceInformationKind::AssociationEndpoint).get();
        for (uint32_t i = 0; i < devs.Size(); ++i) {
            auto d = devs.GetAt(i);
            const auto name = QString::fromWCharArray(d.Name().c_str()).trimmed();
            if (name.isEmpty()) continue;
            QString addr;
            bool conn = false;
            auto p = d.Properties();
            if (p.HasKey(L"System.Devices.Aep.DeviceAddress")) {
                if (auto v = p.Lookup(L"System.Devices.Aep.DeviceAddress").try_as<winrt::hstring>())
                    addr = QString::fromWCharArray(v->c_str()).remove(':').toLower();
            }
            if (p.HasKey(L"System.Devices.Aep.IsConnected")) {
                if (auto v = p.Lookup(L"System.Devices.Aep.IsConnected").try_as<bool>())
                    conn = *v;
            }
            if (!addr.isEmpty() && seenAddresses.contains(addr)) continue;
            const QString id = addr.isEmpty() ? QString::fromWCharArray(d.Id().c_str()) : ("ble:" + addr);
            rows << QVariantMap{
                {"id", id}, {"name", name}, {"active", conn},
                {"level", conn && !addr.isEmpty() ? charge(addr) : -1},
                {"paired", true}, {"ble", true}, {"external", true},
                {"detail", conn ? "BLE · Подключено" : "BLE · Сопряжено"}
            };
        }
    } catch (...) {}
}

QVariantMap nearby(QString target, bool doForget = false) {
    const int radioOn = queryRadioPower(true);
    if (radioOn == 0) return reply("Bluetooth выключен", {}, 0);

    BLUETOOTH_FIND_RADIO_PARAMS radioQuery{sizeof(radioQuery)};
    HANDLE radio=nullptr;
    auto radios=BluetoothFindFirstRadio(&radioQuery,&radio);
    if (!radios) return reply("Bluetooth выключен или адаптер отсутствует", {}, radioOn);
    BluetoothFindRadioClose(radios);
    BLUETOOTH_DEVICE_SEARCH_PARAMS query{sizeof(query),TRUE,TRUE,TRUE,TRUE,BOOL(target.isEmpty() && !doForget),2,radio};
    BLUETOOTH_DEVICE_INFO info{sizeof(info)};
    auto scan=BluetoothFindFirstDevice(&query,&info);
    QVariantList rows;
    QSet<QString> seenAddresses;
    QString status;
    if (scan) {
        do {
            auto id=QString("%1").arg(info.Address.ullLong,12,16,QLatin1Char('0')).toLower();
            if (doForget && target == id) {
                DWORD code = BluetoothRemoveDevice(&info.Address);
                status = code ? QString("Не удалось удалить устройство · %1").arg(code) : "Устройство удалено";
                if (!code) continue;
            }
            if (!doForget && target==id && !info.fConnected) {
                DWORD code=ERROR_SUCCESS;
                if (!info.fAuthenticated)
                    code=BluetoothAuthenticateDeviceEx(nullptr,radio,&info,nullptr,MITMProtectionNotRequired);
                else {
                    GUID sink={0x0000110b,0,0x1000,{0x80,0,0,0x80,0x5f,0x9b,0x34,0xfb}};
                    code=BluetoothSetServiceState(radio,&info,&sink,BLUETOOTH_SERVICE_ENABLE);
                }
                status=code ? QString("Используйте подключение в Windows · %1").arg(code) : "Запрос передан Windows";
                BluetoothGetDeviceInfo(radio,&info);
            }
            seenAddresses.insert(id);
            auto name=QString::fromWCharArray(info.szName);
            QVariantMap row{{"id",id},{"name",name.isEmpty() ? id : name},{"active",bool(info.fConnected)},
                {"level",info.fConnected ? charge(id) : -1},{"paired",bool(info.fAuthenticated)},
                {"ble",false},
                {"external",bool(info.fAuthenticated && ((info.ulClassofDevice>>8)&31)!=4)},
                {"detail",info.fConnected ? "Подключено" : info.fAuthenticated ? "Сопряжено" : "Доступно"}};
            if (info.fConnected) rows.prepend(row); else rows.append(row);
        } while (BluetoothFindNextDevice(scan,&info));
        BluetoothFindDeviceClose(scan);
    }
    CloseHandle(radio);
    appendBleDevices(rows, seenAddresses);
    return reply(rows.isEmpty() ? "Устройства не найдены" : status, rows, radioOn >= 0 ? radioOn : 1);
}
}

Radios::Radios(bool preview) : demo(preview) {
    connect(&job,&QFutureWatcher<QVariantMap>::finished,this,[this]{
        (bluetoothJob ? bluetooth : wifi)=job.result();
        pending=false;
        emit changed();
    });
}

void Radios::request(bool bt, QString id, QString password) {
    if (pending) return;
    if (demo) {
        QVariantList rows;
        for (int i=0;i<3;i++) {
            QString key=QString::number(i);
            rows << QVariantMap{{"id",key},{"name",(bt ? QStringList{"Studio Buds","Luna Speaker","Keychron BLE"} :
                QStringList{"Lunaria 5G","Garden","Guest"})[i]},{"level",bt ? (i==0 ? 82 : i==2 ? 91 : -1) : 96-i*24},
                {"active",id.isEmpty()?i==0:id==key},{"paired",i<3},{"saved",i<2},{"secure",i<2},{"password",false},{"ble",bt && i==2},
                {"detail",bt ? (i==0?"Подключено":i==2?"BLE · Сопряжено":"Сопряжено") : (i==0?"Подключено":i==1?"Сохранено · WPA3":"Открытая сеть")}};
        }
        (bt ? bluetooth : wifi)=reply({},rows,1);
        emit changed();
        return;
    }
    pending=true;
    bluetoothJob=bt;
    emit changed();
    job.setFuture(QtConcurrent::run([bt,id,password]{return bt ? nearby(id) : wireless(id,password);}));
}

void Radios::togglePower(bool bt, bool enable) {
    if (pending) return;
    if (demo) {
        auto &map = bt ? bluetooth : wifi;
        map["enabled"] = enable;
        map["status"] = enable ? "" : (bt ? "Bluetooth выключен" : "Wi-Fi выключен");
        if (!enable) map["rows"] = QVariantList{};
        emit changed();
        return;
    }
    pending = true;
    bluetoothJob = bt;
    emit changed();
    job.setFuture(QtConcurrent::run([bt, enable] {
        const auto err = setRadioPower(bt, enable);
        if (!err.isEmpty()) return reply(err, {}, queryRadioPower(bt));
        QThread::msleep(600);
        return bt ? nearby({}) : wireless({}, {});
    }));
}

void Radios::forget(bool bt, QString id) {
    if (pending || id.isEmpty()) return;
    if (demo) {
        auto &map = bt ? bluetooth : wifi;
        auto rows = map["rows"].toList();
        rows.removeIf([&](const QVariant &v) { return v.toMap()["id"].toString() == id; });
        map["rows"] = rows;
        map["status"] = bt ? "Устройство удалено" : "Профиль сети удалён";
        emit changed();
        return;
    }
    pending = true;
    bluetoothJob = bt;
    emit changed();
    job.setFuture(QtConcurrent::run([bt, id] { return bt ? nearby(id, true) : wireless(id, {}, true); }));
}
