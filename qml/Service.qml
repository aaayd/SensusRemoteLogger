// talks to the app's service on this unit
import QtQuick 2.0

QtObject {
    property string base: ""
    function request(method, path, done) {
        var xhr = new XMLHttpRequest()
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== 4) return
            var o = null
            try { o = JSON.parse(xhr.responseText) } catch (e) { o = null }
            if (done) done(o)
        }
        xhr.open(method, base + path)
        xhr.send()
    }
}
