'use strict';

const languages = [...document.querySelectorAll('[data-example]')];
const examples = [...document.querySelectorAll('[data-code]')];
const status = document.querySelector('.copy-status');
for (const button of languages) {
    button.addEventListener('click', () => {
        for (const language of languages) {
            language.setAttribute('aria-pressed', String(language === button));
        }
        for (const example of examples) {
            example.hidden = example.dataset.code !== button.dataset.example;
        }
        status.textContent = '';
    });
}

document.querySelector('#copy').addEventListener('click', async () => {
    const example = examples.find(item => !item.hidden);
    try {
        await navigator.clipboard.writeText(example.textContent);
        status.textContent = 'Example copied.';
    } catch {
        const range = document.createRange();
        range.selectNodeContents(example);
        const selection = window.getSelection();
        selection.removeAllRanges();
        selection.addRange(range);
        status.textContent = 'Example selected. Use your system copy shortcut.';
    }
});
