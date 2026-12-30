import './foliate-js/view.js'
import { Overlayer } from './foliate-js/overlayer.js'

Object.groupBy ??= (items, keyOf) => {
    const groups = Object.create(null)
    let index = 0
    for (const item of items) (groups[keyOf(item, index++)] ??= []).push(item)
    return groups
}

Map.groupBy ??= (items, keyOf) => {
    const groups = new Map()
    let index = 0
    for (const item of items) {
        const key = keyOf(item, index++)
        if (groups.has(key)) groups.get(key).push(item)
        else groups.set(key, [item])
    }
    return groups
}

const host = window.host
const themes = {
    light: { background: '#ffffff', text: '#1b1b1b', link: '#1a5fb4' },
    sepia: { background: '#f4ecd8', text: '#43351f', link: '#8a4b08' },
    dark: { background: '#16181b', text: '#d0d0d0', link: '#8ab4f8' },
}
const noteColor = '#f5c211'
const minimumImageSize = 64

let view
let notes = []
let annotationTapped = false

const bookCSS = ({ fontSize, theme }) => {
    const { background, text, link } = themes[theme] ?? themes.light
    const recolor = theme === 'light' ? '' : `
        body * {
            color: inherit !important;
            background-color: transparent !important;
        }`
    return `
        html {
            font-size: ${fontSize}% !important;
        }
        html, body {
            color: ${text} !important;
            background: ${background} !important;
        }
        ${recolor}
        a:any-link, a:any-link * {
            color: ${link} !important;
        }
        p, li, blockquote, dd {
            line-height: 1.5;
            hyphens: auto;
            widows: 2;
            orphans: 2;
        }
        img, svg {
            max-width: 100% !important;
        }
        pre {
            white-space: pre-wrap !important;
        }`
}

const setStyle = style => {
    const { background, text } = themes[style.theme] ?? themes.light
    document.documentElement.style.background = background
    document.documentElement.style.color = text
    view?.renderer?.setStyles?.(bookCSS(style))
}

const flattenContents = (items, level = 0) => (items ?? []).flatMap(item => [
    { label: item.label?.trim() ?? '', href: item.href ?? '', level },
    ...flattenContents(item.subitems, level + 1),
])

const image = document.getElementById('image')
const picture = image.querySelector('img')
const zoom = { scale: 1, x: 0, y: 0 }
const pointers = new Map()
let imageMoved = false

const applyZoom = () => {
    picture.style.transform = `translate(${zoom.x}px, ${zoom.y}px) scale(${zoom.scale})`
}

const openImage = source => {
    Object.assign(zoom, { scale: 1, x: 0, y: 0 })
    pointers.clear()
    applyZoom()
    picture.src = source
    image.hidden = false
    host.imageShown(true)
}

const closeImage = () => {
    image.hidden = true
    picture.removeAttribute('src')
    host.imageShown(false)
}

const pinch = () => {
    const [a, b] = [...pointers.values()]
    return {
        distance: Math.hypot(a.x - b.x, a.y - b.y) || 1,
        x: (a.x + b.x) / 2 - innerWidth / 2,
        y: (a.y + b.y) / 2 - innerHeight / 2,
    }
}

image.addEventListener('pointerdown', event => {
    if (!pointers.size) imageMoved = false
    if (pointers.size === 2) return
    image.setPointerCapture(event.pointerId)
    pointers.set(event.pointerId, { x: event.clientX, y: event.clientY, startX: event.clientX, startY: event.clientY })
    if (pointers.size === 2) imageMoved = true
})

image.addEventListener('pointermove', event => {
    const pointer = pointers.get(event.pointerId)
    if (!pointer) return
    if (pointers.size === 2) {
        const before = pinch()
        pointer.x = event.clientX
        pointer.y = event.clientY
        const after = pinch()
        const scale = Math.min(8, Math.max(1, zoom.scale * after.distance / before.distance))
        const ratio = scale / zoom.scale
        zoom.x = after.x - (before.x - zoom.x) * ratio
        zoom.y = after.y - (before.y - zoom.y) * ratio
        zoom.scale = scale
    } else {
        if (Math.hypot(event.clientX - pointer.startX, event.clientY - pointer.startY) > 8) imageMoved = true
        if (zoom.scale > 1) {
            zoom.x += event.clientX - pointer.x
            zoom.y += event.clientY - pointer.y
        }
        pointer.x = event.clientX
        pointer.y = event.clientY
    }
    if (zoom.scale === 1) zoom.x = zoom.y = 0
    applyZoom()
})

const releasePointer = event => {
    if (!pointers.delete(event.pointerId)) return
    if (event.type === 'pointerup' && !pointers.size && !imageMoved) closeImage()
}
image.addEventListener('pointerup', releasePointer)
image.addEventListener('pointercancel', releasePointer)

const imageSource = target => {
    const element = target.closest?.('img, image')
    if (!element) return null
    const { width, height } = element.getBoundingClientRect()
    if (width < minimumImageSize || height < minimumImageSize) return null
    return element.localName === 'img' ? element.src : element.href?.baseVal
}

const tapPage = x => {
    const position = x / innerWidth
    if (position < 0.3) view.goLeft()
    else if (position > 0.7) view.goRight()
    else host.showMenu()
}

const connectDocument = doc => {
    let hadSelection = false
    doc.addEventListener('pointerdown', () => {
        hadSelection = !(doc.getSelection()?.isCollapsed ?? true)
    }, true)
    doc.addEventListener('click', event => {
        const source = view.isFixedLayout ? null : imageSource(event.target)
        if (source) {
            event.preventDefault()
            event.stopImmediatePropagation()
            openImage(source)
            return
        }
        if (hadSelection) return
        annotationTapped = false
        const frame = doc.defaultView.frameElement
        const { left, width } = frame.getBoundingClientRect()
        const x = left + event.clientX * width / frame.offsetWidth
        setTimeout(() => {
            if (!annotationTapped && !event.defaultPrevented) tapPage(x)
        })
    }, true)
}

const languageText = value => typeof value === 'string' ? value
    : Object.values(value ?? {})[0] ?? ''

const personText = value => typeof value === 'string' ? value : languageText(value?.name)

const sendDetails = async (file, book) => {
    if (file.endsWith('.epub')) return
    const { title, author } = book.metadata ?? {}
    const comic = file.endsWith('.cbz')
    const cover = await Promise.resolve(book.getCover?.()).catch(() => null)
    const bytes = cover ? new Uint8Array(await cover.arrayBuffer()) : null
    let binary = ''
    for (let i = 0; i < (bytes?.length ?? 0); i += 0x8000)
        binary += String.fromCharCode(...bytes.subarray(i, i + 0x8000))
    host.details(JSON.stringify({
        title: comic ? '' : languageText(title).trim(),
        author: [author ?? []].flat().map(personText).filter(Boolean).join(', '),
        cover: btoa(binary),
    }))
}

const open = async ({ file, cfi, notes: savedNotes, style }) => {
    try {
        notes = savedNotes
        view = document.createElement('foliate-view')
        document.body.prepend(view)
        await view.open(file)

        const { book, renderer } = view
        book.transformTarget?.addEventListener('data', ({ detail }) => {
            detail.data = Promise.resolve(detail.data).catch(error => {
                console.error(`Cannot load ${detail.name}`, error)
                return ''
            })
        })
        view.addEventListener('click', event => tapPage(event.clientX))
        view.addEventListener('load', ({ detail }) => connectDocument(detail.doc))
        view.addEventListener('relocate', ({ detail }) => {
            const fraction = detail.fraction ?? 0
            const foot = renderer.feet?.at(-1)
            if (foot) foot.textContent = `${Math.round(fraction * 100)} %`
            host.relocated(JSON.stringify({
                cfi: detail.cfi,
                fraction,
                chapter: detail.tocItem?.label?.trim() ?? '',
            }))
        })
        view.addEventListener('external-link', event => {
            event.preventDefault()
            host.openLink(event.detail.href_)
        })
        view.addEventListener('create-overlay', ({ detail }) => {
            for (const value of notes)
                if (view.resolveNavigation(value)?.index === detail.index)
                    view.addAnnotation({ value }).catch(console.error)
        })
        view.addEventListener('draw-annotation', ({ detail }) =>
            detail.draw(Overlayer.highlight, { color: noteColor }))
        view.addEventListener('show-annotation', ({ detail }) => {
            annotationTapped = true
            host.noteTapped(detail.value)
        })

        renderer.setAttribute('animated', '')
        renderer.setAttribute('margin', '32px')
        renderer.setAttribute('gap', '8%')
        setStyle(style)
        host.opened(JSON.stringify(flattenContents(book.toc)))
        await view.init({ lastLocation: cfi || null })
        sendDetails(file, book).catch(console.error)
    } catch (error) {
        console.error(error)
        host.failed(String(error?.message ?? error))
    }
}

const selection = () => {
    for (const { doc, index } of view?.renderer.getContents() ?? []) {
        const selected = doc.getSelection()
        if (!selected?.rangeCount || selected.isCollapsed) continue
        const text = selected.toString().replace(/\s+/g, ' ').trim()
        if (!text) continue
        const cfi = index == null ? view.lastLocation?.cfi : view.getCFI(index, selected.getRangeAt(0))
        return { cfi: cfi ?? '', text }
    }
    return null
}

const addNote = value => {
    if (!notes.includes(value)) notes.push(value)
    view.deselect()
    view.addAnnotation({ value }).catch(console.error)
}

const removeNote = value => {
    notes = notes.filter(note => note !== value)
    view.deleteAnnotation({ value }).catch(console.error)
}

window.reader = {
    open, setStyle, selection, addNote, removeNote, closeImage,
    goTo: target => { view.goTo(target) },
}

host.ready()
