#!/system/bin/sh
# Velora Hook — root manager "Action" button opens the manager UI
am start -n com.velorahook.ui/.MainActivity >/dev/null 2>&1
