.class public Lcom/android/server/wifi/Pw5Wifi;
.super Landroid/content/BroadcastReceiver;

# Shows the Kindle's shared connection as an ordinary Wi-Fi network called "Kindle Wi-Fi".
# Display only: it follows Android's own connectivity state and touches no hardware.

.field private static sContext:Landroid/content/Context;
.field private static sInfo:Landroid/net/wifi/WifiInfo;

.method static constructor <clinit>()V
    .registers 1
    new-instance v0, Landroid/net/wifi/WifiInfo;
    invoke-direct {v0}, Landroid/net/wifi/WifiInfo;-><init>()V
    sput-object v0, Lcom/android/server/wifi/Pw5Wifi;->sInfo:Landroid/net/wifi/WifiInfo;
    return-void
.end method

.method public constructor <init>()V
    .registers 1
    invoke-direct {p0}, Landroid/content/BroadcastReceiver;-><init>()V
    return-void
.end method

.method public static start(Landroid/content/Context;)V
    .registers 4
    sput-object p0, Lcom/android/server/wifi/Pw5Wifi;->sContext:Landroid/content/Context;
    new-instance v0, Lcom/android/server/wifi/Pw5Wifi;
    invoke-direct {v0}, Lcom/android/server/wifi/Pw5Wifi;-><init>()V
    new-instance v1, Landroid/content/IntentFilter;
    const-string v2, "android.net.conn.CONNECTIVITY_CHANGE"
    invoke-direct {v1, v2}, Landroid/content/IntentFilter;-><init>(Ljava/lang/String;)V
    invoke-virtual {p0, v0, v1}, Landroid/content/Context;->registerReceiver(Landroid/content/BroadcastReceiver;Landroid/content/IntentFilter;)Landroid/content/Intent;
    invoke-static {}, Lcom/android/server/wifi/Pw5Wifi;->update()V
    return-void
.end method

.method public onReceive(Landroid/content/Context;Landroid/content/Intent;)V
    .registers 3
    invoke-static {}, Lcom/android/server/wifi/Pw5Wifi;->update()V
    return-void
.end method

.method public static info()Landroid/net/wifi/WifiInfo;
    .registers 1
    sget-object v0, Lcom/android/server/wifi/Pw5Wifi;->sInfo:Landroid/net/wifi/WifiInfo;
    return-object v0
.end method

.method private static send(Landroid/content/Intent;)V
    .registers 3
    const/high16 v0, 0x4000000
    invoke-virtual {p0, v0}, Landroid/content/Intent;->addFlags(I)Landroid/content/Intent;
    sget-object v0, Lcom/android/server/wifi/Pw5Wifi;->sContext:Landroid/content/Context;
    sget-object v1, Landroid/os/UserHandle;->ALL:Landroid/os/UserHandle;
    invoke-virtual {v0, p0, v1}, Landroid/content/Context;->sendStickyBroadcastAsUser(Landroid/content/Intent;Landroid/os/UserHandle;)V
    return-void
.end method

.method public static update()V
    .registers 9
    const-class v8, Lcom/android/server/wifi/Pw5Wifi;
    monitor-enter v8
    :try_start
    sget-object v0, Lcom/android/server/wifi/Pw5Wifi;->sContext:Landroid/content/Context;
    if-eqz v0, :out
    invoke-static {}, Landroid/os/Binder;->clearCallingIdentity()J
    move-result-wide v6

    const-string v1, "connectivity"
    invoke-virtual {v0, v1}, Landroid/content/Context;->getSystemService(Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v0
    check-cast v0, Landroid/net/ConnectivityManager;
    invoke-virtual {v0}, Landroid/net/ConnectivityManager;->getActiveNetworkInfo()Landroid/net/NetworkInfo;
    move-result-object v0

    new-instance v1, Landroid/net/wifi/WifiInfo;
    invoke-direct {v1}, Landroid/net/wifi/WifiInfo;-><init>()V
    const-string v2, "02:00:00:00:00:00"
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setMacAddress(Ljava/lang/String;)V
    if-eqz v0, :offline
    invoke-virtual {v0}, Landroid/net/NetworkInfo;->isConnected()Z
    move-result v2
    if-eqz v2, :offline

    const-string v2, "Kindle Wi-Fi"
    invoke-static {v2}, Landroid/net/wifi/WifiSsid;->createFromAsciiEncoded(Ljava/lang/String;)Landroid/net/wifi/WifiSsid;
    move-result-object v2
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setSSID(Landroid/net/wifi/WifiSsid;)V
    const-string v2, "02:00:00:00:00:01"
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setBSSID(Ljava/lang/String;)V
    const/4 v2, 0x0
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setNetworkId(I)V
    const/16 v2, -0x32
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setRssi(I)V
    const/16 v2, 0x41
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setLinkSpeed(I)V
    const/16 v2, 0x985
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setFrequency(I)V
    sget-object v2, Landroid/net/wifi/SupplicantState;->COMPLETED:Landroid/net/wifi/SupplicantState;
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setSupplicantState(Landroid/net/wifi/SupplicantState;)V
    const-string v2, "10.0.2.15"
    invoke-static {v2}, Landroid/net/NetworkUtils;->numericToInetAddress(Ljava/lang/String;)Ljava/net/InetAddress;
    move-result-object v2
    invoke-virtual {v1, v2}, Landroid/net/wifi/WifiInfo;->setInetAddress(Ljava/net/InetAddress;)V
    goto :publish

    :offline
    new-instance v0, Landroid/net/NetworkInfo;
    const/4 v2, 0x1
    const/4 v3, 0x0
    const-string v4, "WIFI"
    const-string v5, ""
    invoke-direct {v0, v2, v3, v4, v5}, Landroid/net/NetworkInfo;-><init>(IILjava/lang/String;Ljava/lang/String;)V
    sget-object v2, Landroid/net/NetworkInfo$DetailedState;->DISCONNECTED:Landroid/net/NetworkInfo$DetailedState;
    const/4 v3, 0x0
    invoke-virtual {v0, v2, v3, v3}, Landroid/net/NetworkInfo;->setDetailedState(Landroid/net/NetworkInfo$DetailedState;Ljava/lang/String;Ljava/lang/String;)V

    :publish
    sput-object v1, Lcom/android/server/wifi/Pw5Wifi;->sInfo:Landroid/net/wifi/WifiInfo;

    new-instance v2, Landroid/content/Intent;
    const-string v3, "android.net.wifi.WIFI_STATE_CHANGED"
    invoke-direct {v2, v3}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V
    const/4 v4, 0x3
    const-string v3, "wifi_state"
    invoke-virtual {v2, v3, v4}, Landroid/content/Intent;->putExtra(Ljava/lang/String;I)Landroid/content/Intent;
    const-string v3, "previous_wifi_state"
    invoke-virtual {v2, v3, v4}, Landroid/content/Intent;->putExtra(Ljava/lang/String;I)Landroid/content/Intent;
    invoke-static {v2}, Lcom/android/server/wifi/Pw5Wifi;->send(Landroid/content/Intent;)V

    new-instance v2, Landroid/content/Intent;
    const-string v3, "android.net.wifi.STATE_CHANGE"
    invoke-direct {v2, v3}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V
    const-string v3, "networkInfo"
    invoke-virtual {v2, v3, v0}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;
    const-string v3, "linkProperties"
    new-instance v4, Landroid/net/LinkProperties;
    invoke-direct {v4}, Landroid/net/LinkProperties;-><init>()V
    invoke-virtual {v2, v3, v4}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;
    invoke-virtual {v0}, Landroid/net/NetworkInfo;->isConnected()Z
    move-result v3
    if-eqz v3, :no_info
    const-string v3, "wifiInfo"
    invoke-virtual {v2, v3, v1}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;
    const-string v3, "bssid"
    const-string v4, "02:00:00:00:00:01"
    invoke-virtual {v2, v3, v4}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;
    :no_info
    invoke-static {v2}, Lcom/android/server/wifi/Pw5Wifi;->send(Landroid/content/Intent;)V

    new-instance v2, Landroid/content/Intent;
    const-string v3, "android.net.wifi.RSSI_CHANGED"
    invoke-direct {v2, v3}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V
    const-string v3, "newRssi"
    invoke-virtual {v1}, Landroid/net/wifi/WifiInfo;->getRssi()I
    move-result v4
    invoke-virtual {v2, v3, v4}, Landroid/content/Intent;->putExtra(Ljava/lang/String;I)Landroid/content/Intent;
    invoke-static {v2}, Lcom/android/server/wifi/Pw5Wifi;->send(Landroid/content/Intent;)V

    invoke-static {v6, v7}, Landroid/os/Binder;->restoreCallingIdentity(J)V
    :out
    :try_end
    .catchall {:try_start .. :try_end} :fail
    monitor-exit v8
    return-void
    :fail
    move-exception v0
    monitor-exit v8
    throw v0
.end method

# The one saved network
.method public static configs()Ljava/util/List;
    .registers 4
    new-instance v0, Ljava/util/ArrayList;
    invoke-direct {v0}, Ljava/util/ArrayList;-><init>()V
    new-instance v1, Landroid/net/wifi/WifiConfiguration;
    invoke-direct {v1}, Landroid/net/wifi/WifiConfiguration;-><init>()V
    const-string v2, "\"Kindle Wi-Fi\""
    iput-object v2, v1, Landroid/net/wifi/WifiConfiguration;->SSID:Ljava/lang/String;
    const/4 v2, 0x0
    iput v2, v1, Landroid/net/wifi/WifiConfiguration;->networkId:I
    iput v2, v1, Landroid/net/wifi/WifiConfiguration;->status:I
    const/4 v2, 0x1
    iget-object v3, v1, Landroid/net/wifi/WifiConfiguration;->allowedKeyManagement:Ljava/util/BitSet;
    invoke-virtual {v3, v2}, Ljava/util/BitSet;->set(I)V
    invoke-virtual {v0, v1}, Ljava/util/ArrayList;->add(Ljava/lang/Object;)Z
    return-object v0
.end method

# The one network in range, while the Kindle is online
.method public static scan()Ljava/util/List;
    .registers 11
    new-instance v0, Ljava/util/ArrayList;
    invoke-direct {v0}, Ljava/util/ArrayList;-><init>()V
    sget-object v1, Lcom/android/server/wifi/Pw5Wifi;->sInfo:Landroid/net/wifi/WifiInfo;
    invoke-virtual {v1}, Landroid/net/wifi/WifiInfo;->getBSSID()Ljava/lang/String;
    move-result-object v4
    if-eqz v4, :none
    new-instance v2, Landroid/net/wifi/ScanResult;
    const-string v3, "Kindle Wi-Fi"
    invoke-static {v3}, Landroid/net/wifi/WifiSsid;->createFromAsciiEncoded(Ljava/lang/String;)Landroid/net/wifi/WifiSsid;
    move-result-object v3
    const-string v5, "[WPA2-PSK-CCMP][ESS]"
    const/16 v6, -0x32
    const/16 v7, 0x985
    invoke-static {}, Landroid/os/SystemClock;->elapsedRealtime()J
    move-result-wide v8
    const-wide/16 v0, 0x3e8
    mul-long/2addr v8, v0
    invoke-direct/range {v2 .. v9}, Landroid/net/wifi/ScanResult;-><init>(Landroid/net/wifi/WifiSsid;Ljava/lang/String;Ljava/lang/String;IIJ)V
    new-instance v0, Ljava/util/ArrayList;
    invoke-direct {v0}, Ljava/util/ArrayList;-><init>()V
    invoke-virtual {v0, v2}, Ljava/util/ArrayList;->add(Ljava/lang/Object;)Z
    :none
    return-object v0
.end method
