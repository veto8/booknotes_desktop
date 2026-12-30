let sending = Promise.resolve()
let lastWheel = 0

const send = (name, value = '') => {
    sending = sending
        .then(() => fetch(`../event/${name}`, { method: 'POST', body: String(value) }))
        .catch(console.error)
}

window.host = new Proxy({}, {
    get: (_, name) => value => {
        if (name === 'details') {
            const { title, author } = JSON.parse(value)
            send(name, JSON.stringify({ title, author }))
        } else send(name, value)
    },
})

const page = () => document.querySelector('foliate-view')

const turn = forward => forward ? page()?.goRight() : page()?.goLeft()

const onKey = event => {
    const forward = ['ArrowRight', 'ArrowDown', 'PageDown', ' '].includes(event.key)
    if (!forward && !['ArrowLeft', 'ArrowUp', 'PageUp'].includes(event.key)) return
    event.preventDefault()
    turn(forward)
}

const onWheel = event => {
    if (event.ctrlKey || Math.abs(event.deltaY) < 4 || event.timeStamp - lastWheel < 350) return
    lastWheel = event.timeStamp
    turn(event.deltaY > 0)
}

const connect = doc => {
    let before = ''
    const selected = () => doc.getSelection()?.toString() ?? ''
    doc.addEventListener('keydown', onKey)
    doc.addEventListener('wheel', onWheel, { passive: true })
    doc.addEventListener('pointerdown', () => { before = selected() }, true)
    doc.addEventListener('click', event => {
        const now = selected()
        if (now && now !== before) event.stopImmediatePropagation()
    }, true)
}

const commands = {
    open: options => {
        window.reader.open(options)
        page().addEventListener('load', ({ detail }) => connect(detail.doc))
    },
    setStyle: style => window.reader.setStyle(style),
    addNote: cfi => window.reader.addNote(cfi),
    removeNote: cfi => window.reader.removeNote(cfi),
    goTo: target => window.reader.goTo(target),
    turn,
    selection: mode => send('selection', JSON.stringify({ mode, ...window.reader.selection() })),
}

const pause = time => new Promise(resolve => setTimeout(resolve, time))

const receive = async () => {
    for (;;) {
        try {
            const answer = await fetch('../commands', { method: 'POST' })
            if (answer.status === 404) return
            if (answer.status !== 200) continue
            const { name, value } = await answer.json()
            commands[name]?.(value)
        } catch (error) {
            console.error(error)
            await pause(1000)
        }
    }
}

document.addEventListener('keydown', onKey)
receive()
