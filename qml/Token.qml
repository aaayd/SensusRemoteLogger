// the 16 letters of the token
import QtQuick 2.0

Entry {
    id: pg
    property string text: ""
    signal edited()                               // the note is about what was there before
    signal entered(string token)
    title: "Token"; fixed: true
    good: text.length === 16
    help: "16 small letters, from the owner of the log server. " + text.length + " of 16 entered."
    rows: [["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"], ["a", "s", "d", "f", "g", "h", "j", "k", "l"], ["z", "x", "c", "v", "b", "n", "m", "DEL"]]
    shown: fours()
    function fours() {                            // easier to compare with the paper it is on
        var s = ""
        for (var i = 0; i < 16; i++) s += (i && i % 4 === 0 ? "  " : "") + (i < text.length ? text.charAt(i) : "·")
        return s
    }
    onPress: { edited(); if (key === "DEL") text = text.slice(0, -1); else if (text.length < 16) text += key }
    onDone: entered(text)
}
