#include <winsock2.h>
#include <windows.h>
#include <wlanapi.h>
#include <bluetoothapis.h>
#include <setupapi.h>
#include <QtConcurrentRun>
#include <QThread>
#include <QUuid>
#include "Radios.h"

namespace {
QVariantMap reply(QString status, QVariantList rows = {}) {
    return {{"status",status},{"rows",rows}};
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

QVariantMap wireless(QString target, QString password) {
    Wlan w;
    DWORD version=0;
    DWORD err = WlanOpenHandle(2,nullptr,&version,&w.handle);
    if (err) return reply(failure(err));
    err = WlanEnumInterfaces(w.handle,nullptr,&w.interfaces);
    if (err) return reply(failure(err));
    if (!w.interfaces->dwNumberOfItems) return reply("Адаптер Wi-Fi не найден");
    QVariantList rows;
    QString status;
    if (target.isEmpty()) {
        for (DWORD i=0;i<w.interfaces->dwNumberOfItems;++i)
            WlanScan(w.handle,&w.interfaces->InterfaceInfo[i].InterfaceGuid,nullptr,nullptr,nullptr);
        QThread::msleep(1500);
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
            for (DWORD j=0;j<list->dwNumberOfItems;++j) {
                auto &n=list->Network[j];
                if (!n.dot11Ssid.uSSIDLength || n.dot11BssType != dot11_BSS_type_infrastructure) continue;
                QByteArray ssid(reinterpret_cast<char *>(n.dot11Ssid.ucSSID),int(n.dot11Ssid.uSSIDLength));
                QString name=QString::fromUtf8(ssid);
                const bool active=n.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED;
                const bool saved=n.strProfileName[0]!=0;
                const bool personal=n.dot11DefaultAuthAlgorithm==DOT11_AUTH_ALGO_RSNA_PSK &&
                                    n.dot11DefaultCipherAlgorithm==DOT11_CIPHER_ALGO_CCMP;
                const QString key=QUuid(guid).toString()+QString::fromLatin1(ssid.toHex())+
                    "/"+QString::number(n.dot11DefaultAuthAlgorithm);
                if (handled && key==target && pass==1)
                    status = active!=disconnect ? (active ? "Подключено" : "Отключено") :
                        "Изменение не подтверждено. Обновите список";
                if (!handled && key==target) {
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
                            xml=QStringLiteral("<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"
                                "<name>Lunaria</name><SSIDConfig><SSID><hex>%1</hex></SSID></SSIDConfig>"
                                "<connectionType>ESS</connectionType><connectionMode>manual</connectionMode>"
                                "<MSM><security><authEncryption><authentication>WPA2PSK</authentication>"
                                "<encryption>AES</encryption><useOneX>false</useOneX></authEncryption>"
                                "<sharedKey><keyType>passPhrase</keyType><protected>false</protected>"
                                "<keyMaterial>%2</keyMaterial></sharedKey></security></MSM></WLANProfile>")
                                .arg(QString::fromLatin1(ssid.toHex()),password.toHtmlEscaped());
                            p.wlanConnectionMode=wlan_connection_mode_temporary_profile;
                            p.strProfile=reinterpret_cast<LPCWSTR>(xml.utf16());
                        } else {
                            WlanFreeMemory(list);
                            return reply(personal ? "Пароль WPA2 должен содержать 8–63 символа" : "Настройте профиль в Windows");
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
                QVariantMap row{{"id",key},{"name",name},{"active",active},{"level",int(n.wlanSignalQuality)},
                    {"secure",bool(n.bSecurityEnabled)},{"password",!saved && personal && !active},
                    {"external",!active && !saved && n.bSecurityEnabled && !personal},
                    {"detail",active ? "Подключено" : saved ? "Сохранено" : !n.bSecurityEnabled ? "Открытая сеть" :
                         personal ? "WPA2" : "Профиль Windows"}};
                if (active) rows.prepend(row); else rows.append(row);
            }
            WlanFreeMemory(list);
            if (!retry) break;
            const auto prefix=QUuid(guid).toString();
            rows.removeIf([&](const QVariant &v){return v.toMap()["id"].toString().startsWith(prefix);});
            QThread::msleep(2400);
        }
    }
    if (!target.isEmpty() && !handled) status="Сеть больше не доступна";
    return reply(status.isEmpty() && rows.isEmpty() ? "Сетей нет. Проверьте Wi-Fi" : status, rows);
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

QVariantMap nearby(QString target) {
    BLUETOOTH_FIND_RADIO_PARAMS radioQuery{sizeof(radioQuery)};
    HANDLE radio=nullptr;
    auto radios=BluetoothFindFirstRadio(&radioQuery,&radio);
    if (!radios) return reply("Bluetooth выключен или адаптер отсутствует");
    BluetoothFindRadioClose(radios);
    BLUETOOTH_DEVICE_SEARCH_PARAMS query{sizeof(query),TRUE,TRUE,TRUE,TRUE,BOOL(target.isEmpty()),3,radio};
    BLUETOOTH_DEVICE_INFO info{sizeof(info)};
    auto scan=BluetoothFindFirstDevice(&query,&info);
    QVariantList rows;
    QString status;
    if (scan) {
        do {
            auto id=QString("%1").arg(info.Address.ullLong,12,16,QLatin1Char('0'));
            if (target==id && !info.fConnected) {
                DWORD code=ERROR_SUCCESS;
                if (!info.fAuthenticated)
                    code=BluetoothAuthenticateDeviceEx(nullptr,radio,&info,nullptr,MITMProtectionNotRequired);
                else {
                    // Enable the remote audio sink profile for paired speakers/headphones.
                    GUID sink={0x0000110b,0,0x1000,{0x80,0,0,0x80,0x5f,0x9b,0x34,0xfb}};
                    code=BluetoothSetServiceState(radio,&info,&sink,BLUETOOTH_SERVICE_ENABLE);
                }
                status=code ? QString("Используйте подключение в Windows · %1").arg(code) : "Запрос передан Windows";
                BluetoothGetDeviceInfo(radio,&info);
            }
            auto name=QString::fromWCharArray(info.szName);
            rows << QVariantMap{{"id",id},{"name",name.isEmpty() ? id : name},{"active",bool(info.fConnected)},
                {"level",info.fConnected ? charge(id) : -1},{"paired",bool(info.fAuthenticated)},
                {"external",bool(info.fAuthenticated && ((info.ulClassofDevice>>8)&31)!=4)},
                {"detail",info.fConnected ? "Подключено" : info.fAuthenticated ? "Сопряжено" : "Доступно"}};
        } while (BluetoothFindNextDevice(scan,&info));
        BluetoothFindDeviceClose(scan);
    }
    CloseHandle(radio);
    return reply(rows.isEmpty() ? "Устройства не найдены" : status,rows);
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
            rows << QVariantMap{{"id",key},{"name",(bt ? QStringList{"Studio Buds","Luna Speaker","Keyboard"} :
                QStringList{"Lunaria","Garden","Guest"})[i]},{"level",bt ? (i==0 ? 82 : -1) : 96-i*24},
                {"active",id.isEmpty()?i==0:id==key},{"paired",i<2},{"secure",i<2},{"password",false},
                {"detail",i==0?"Подключено":i==1?"Сохранено":"Доступно"}};
        }
        (bt ? bluetooth : wifi)=reply({},rows);
        emit changed();
        return;
    }
    pending=true;
    bluetoothJob=bt;
    emit changed();
    job.setFuture(QtConcurrent::run([bt,id,password]{return bt ? nearby(id) : wireless(id,password);}));
}
