// the address of the log server. Everybody has an own one
import QtQuick 2.0

Entry {
    id: pg
    property string text: ""
    signal edited()
    signal entered(string address)
    title: "Log server"
    good: text.length > 3
    shown: text === "" ? "logs.example.com" : text + "|"
    help: "The address of your own tus server, such as logs.example.com. If its uploads are not under /files/, add the path."
    rows: [["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"], ["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"], ["a", "s", "d", "f", "g", "h", "j", "k", "l", "-"], ["z", "x", "c", "v", "b", "n", "m", ".", "/", "DEL"]]
    onPress: { edited(); if (key === "DEL") text = text.slice(0, -1); else if (text.length < 200) text += key }
    onDone: entered(text)
}
