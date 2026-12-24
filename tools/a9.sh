# Shared by the tools that talk to the phone while it runs Android. SERIAL chooses the phone if more than one is connected.
cd "$(dirname "$0")/.."
if [ -z "$SERIAL" ]; then
	SERIAL=$(adb devices | awk '$2 == "device" {print $1}')
	[ "$(echo "$SERIAL" | grep -c .)" = 1 ] || { echo "connect exactly one phone with USB debugging, or set SERIAL"; exit 1; }
fi
root() { adb -s "$SERIAL" shell "su -c '$1'" | tr -d '\r'; }
[ "$(root 'id -u')" = 0 ] || { echo "the phone has to be rooted, and root allowed for the shell"; exit 1; }
[ "$(adb -s "$SERIAL" shell getprop ro.product.model | tr -d '\r')" = "A9 Pro" ] || { echo "this is not an A9 Pro"; exit 1; }
adb -s "$SERIAL" shell getprop | grep -q g2029upt_v1_gi_ym_a9pro64_r || { echo "this A9 Pro has another board or Android version than the tested one (g2029upt_v1_gi_ym_a9pro64_r). Stopping."; exit 1; }
