.class public Lcom/pw5/exit/PinReceiver;
.super Landroid/content/BroadcastReceiver;

# After the first boot, put "Exit to Kindle" on the home screen. Only once, so it stays
# gone if the user removes it.

.method public constructor <init>()V
    .registers 1
    invoke-direct {p0}, Landroid/content/BroadcastReceiver;-><init>()V
    return-void
.end method

.method public onReceive(Landroid/content/Context;Landroid/content/Intent;)V
    .registers 9
    const-string v0, "pinned"
    invoke-virtual {p1, v0}, Landroid/content/Context;->getFileStreamPath(Ljava/lang/String;)Ljava/io/File;
    move-result-object v1
    invoke-virtual {v1}, Ljava/io/File;->exists()Z
    move-result v1
    if-nez v1, :done
    :try_start
    const/4 v1, 0x0
    invoke-virtual {p1, v0, v1}, Landroid/content/Context;->openFileOutput(Ljava/lang/String;I)Ljava/io/FileOutputStream;
    move-result-object v1
    invoke-virtual {v1}, Ljava/io/FileOutputStream;->close()V
    :try_end
    .catch Ljava/io/IOException; {:try_start .. :try_end} :failed

    new-instance v0, Landroid/content/Intent;
    const-string v1, "android.intent.action.MAIN"
    invoke-direct {v0, v1}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V
    const-string v1, "android.intent.category.LAUNCHER"
    invoke-virtual {v0, v1}, Landroid/content/Intent;->addCategory(Ljava/lang/String;)Landroid/content/Intent;
    const-class v1, Lcom/pw5/exit/ExitActivity;
    invoke-virtual {v0, p1, v1}, Landroid/content/Intent;->setClass(Landroid/content/Context;Ljava/lang/Class;)Landroid/content/Intent;
    const/high16 v1, 0x10200000
    invoke-virtual {v0, v1}, Landroid/content/Intent;->setFlags(I)Landroid/content/Intent;

    new-instance v2, Landroid/content/Intent;
    const-string v1, "com.android.launcher.action.INSTALL_SHORTCUT"
    invoke-direct {v2, v1}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V
    const-string v1, "android.intent.extra.shortcut.INTENT"
    invoke-virtual {v2, v1, v0}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;
    const-string v1, "android.intent.extra.shortcut.NAME"
    const-string v3, "Exit to Kindle"
    invoke-virtual {v2, v1, v3}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;
    new-instance v3, Landroid/content/Intent$ShortcutIconResource;
    invoke-direct {v3}, Landroid/content/Intent$ShortcutIconResource;-><init>()V
    const-string v1, "android"
    iput-object v1, v3, Landroid/content/Intent$ShortcutIconResource;->packageName:Ljava/lang/String;
    const-string v1, "android:drawable/ic_lock_power_off"
    iput-object v1, v3, Landroid/content/Intent$ShortcutIconResource;->resourceName:Ljava/lang/String;
    const-string v1, "android.intent.extra.shortcut.ICON_RESOURCE"
    invoke-virtual {v2, v1, v3}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;
    const-string v1, "duplicate"
    const/4 v3, 0x0
    invoke-virtual {v2, v1, v3}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Z)Landroid/content/Intent;
    invoke-virtual {p1, v2}, Landroid/content/Context;->sendBroadcast(Landroid/content/Intent;)V
    :done
    return-void
    :failed
    move-exception v0
    return-void
.end method
